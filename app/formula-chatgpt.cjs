'use strict';
// OpenCode owns the OAuth flow and tokens in an Archey-only XDG profile.
// Never read the user's global auth store or the Mesa's credentials.
const fs=require('node:fs/promises');
const path=require('node:path');
const os=require('node:os');
const crypto=require('node:crypto');
const {spawn}=require('node:child_process');
const {PROMPT,parseResponse,imageSize}=require('./formula-api.cjs');
const wait=ms=>new Promise(resolve=>setTimeout(resolve,ms));
function localUrl(base){const u=new URL(base);if(u.protocol!=='http:'||u.hostname!=='127.0.0.1'||!u.port||u.username||u.password||u.pathname!=='/')throw Error('Servidor de login inválido.');return u.origin;}
async function request(lease,method,route,{body,signal,fetchImpl=fetch,timeout=15000}={}){
 const response=await fetchImpl(localUrl(lease.baseUrl)+route,{method,redirect:'error',headers:{Authorization:'Basic '+Buffer.from('opencode:'+lease.password).toString('base64'),'Content-Type':'application/json'},body:body===undefined?undefined:JSON.stringify(body),signal:signal?AbortSignal.any([signal,AbortSignal.timeout(timeout)]):AbortSignal.timeout(timeout)});
 if(!response.ok)throw Error(response.status===401?'A conexão local do ChatGPT expirou. Reabra o aplicativo.':'O serviço de login recusou a operação. Confira a conexão e o modelo.');
 if(response.status===204)return {};
 const text=await response.text();if(text.length>12*1024*1024)throw Error('Resposta do serviço de login excedeu o limite.');
 try{return JSON.parse(text);}catch{throw Error('Resposta inválida do serviço de login.');}
}
function visionModels(list){return (list?.data||[]).filter(m=>m.providerID==='openai'&&m.enabled!==false&&m.status!=='deprecated'&&m.capabilities?.input?.includes('image')).map(m=>({id:m.id,name:m.name||m.id,providerID:m.providerID,variant:m.variants?.some(v=>v.id==='low')?'low':undefined}));}
function oauthConnected(integration){return integration?.connections?.some(c=>c.type==='credential'&&c.method==='oauth'&&!c.status)===true;}
function connectionEnv(base,root,password){
 const env={...base,XDG_DATA_HOME:path.join(root,'data'),XDG_CONFIG_HOME:path.join(root,'config'),XDG_CACHE_HOME:path.join(root,'cache'),XDG_STATE_HOME:path.join(root,'state'),OPENCODE_CONFIG_DIR:path.join(root,'config'),OPENCODE_CONFIG_CONTENT:JSON.stringify({permission:{'*':'deny'}}),OPENCODE_DISABLE_PROJECT_CONFIG:'1',OPENCODE_DISABLE_GLOBAL_CONFIG:'1',OPENCODE_DISABLE_CLAUDE_CODE:'1',OPENCODE_SERVER_PASSWORD:password};
 for(const name of Object.keys(env))if(/API_KEY$|AUTH_TOKEN$|ACCESS_TOKEN$/.test(name)||['OPENCODE_CONFIG','OPENCODE_AUTH_JSON','OPENAI_BASE_URL','OPENAI_API_BASE','CODEX_HOME'].includes(name))delete env[name];
 return env;
}
class ChatGptConnection{
 constructor(profile,{binary,openExternal,spawnImpl=spawn,requestImpl=request}={}){this.profile=profile;this.binary=binary;this.openExternal=openExternal;this.spawn=spawnImpl;this.request=requestImpl;this.child=null;this.lease=null;this.starting=null;this.attempt=null;this.closed=false;}
 async findBinary(){for(const file of [this.binary,path.join(path.dirname(this.profile),'tools/opencode/opencode.exe'),path.join(os.homedir(),'.opencode/bin/opencode.exe'),path.join(os.homedir(),'AppData/Local/Programs/opencode/opencode.exe')].filter(Boolean))if(await fs.stat(file).then(s=>s.isFile(),()=>false))return file;throw Error('OpenCode não encontrado. Instale-o para entrar com sua conta ChatGPT.');}
 async start(){if(this.closed)throw Error('Serviço de login encerrado.');if(this.lease)return this.lease;if(this.starting)return this.starting;
  this.starting=this.boot().finally(()=>{this.starting=null;});return this.starting;
 }
 async boot(){
  const binary=await this.findBinary(),root=path.join(this.profile,'chatgpt-connection');
  if(this.closed)throw Error('Serviço de login encerrado.');
  for(const folder of ['data','config','cache','state','workspace'])await fs.mkdir(path.join(root,folder),{recursive:true});
  if(this.closed)throw Error('Serviço de login encerrado.');
  const password=crypto.randomBytes(32).toString('base64url');
  const env=connectionEnv(process.env,root,password);
  return new Promise((resolve,reject)=>{
   const child=this.spawn(binary,['serve','--hostname','127.0.0.1','--port','0'],{env,cwd:path.join(root,'workspace'),windowsHide:true,stdio:['ignore','pipe','pipe']});this.child=child;
   let ready=false,output='';const timer=setTimeout(()=>{child.kill();reject(Error('O serviço de login demorou a iniciar.'));},25000);
   child.stdout.on('data',chunk=>{output=(output+String(chunk)).slice(-8000);const url=output.match(/http:\/\/127\.0\.0\.1:\d+(?=\s)/)?.[0];if(!url||ready)return;if(this.closed){child.kill();return;}ready=true;clearTimeout(timer);this.lease={baseUrl:localUrl(url),password};resolve(this.lease);});
   child.stderr.on('data',()=>{}); // Provider output may contain authorization URLs.
   child.once('error',()=>{clearTimeout(timer);reject(Error('Não foi possível iniciar o serviço de login.'));});
   child.once('exit',()=>{clearTimeout(timer);if(this.child===child){this.child=null;this.lease=null;this.attempt=null;}if(!ready)reject(Error('O serviço de login encerrou antes de abrir.'));});
  });
 }
 async status(){const lease=await this.start();const list=await this.request(lease,'GET','/api/integration');const integration=list.data?.find(i=>i.id==='openai');const connected=oauthConnected(integration);return {connected,models:connected?visionModels(await this.request(lease,'GET','/api/model')):[],pending:!!this.attempt};}
 async login(){
  if(this.attempt)return {pending:true,mode:this.attempt.mode,instructions:this.attempt.instructions};
  const lease=await this.start();const list=await this.request(lease,'GET','/api/integration');const integration=list.data?.find(i=>i.id==='openai');
  const method=integration?.methods?.find(m=>m.type==='oauth'&&m.id==='chatgpt-token-sharing'&&!m.form)||integration?.methods?.find(m=>m.type==='oauth'&&/chatgpt/i.test(m.label)&&!m.form);
  if(!method)throw Error('Esta versão do OpenCode não oferece login com ChatGPT.');
  const result=await this.request(lease,'POST','/api/integration/openai/connect/oauth',{body:{methodID:method.id}});const a=result.data||result;
  if(!/^[A-Za-z0-9_-]{1,120}$/.test(a.attemptID)||!['auto','code'].includes(a.mode))throw Error('Tentativa de login inválida.');
  const url=new URL(a.url);if(url.protocol!=='https:'||url.username||url.password||!['openai.com','chatgpt.com'].some(domain=>url.hostname===domain||url.hostname.endsWith('.'+domain)))throw Error('Endereço de login não autorizado.');
  this.attempt={id:a.attemptID,mode:a.mode,instructions:String(a.instructions||'').slice(0,2000),expires:Date.now()+15*60000};
  await this.openExternal(url.href);return {pending:true,mode:a.mode,instructions:this.attempt.instructions};
 }
 async poll(){if(!this.attempt)return {status:'idle'};if(Date.now()>this.attempt.expires){await this.cancel();return {status:'expired'};}
  const result=await this.request(await this.start(),'GET','/api/integration/openai/connect/oauth/'+this.attempt.id);const status=(result.data||result).status;
  if(!['pending','complete','failed','expired'].includes(status))throw Error('Estado de login inválido.');if(status!=='pending')this.attempt=null;return {status};
 }
 async complete(code){if(!this.attempt||this.attempt.mode!=='code'||typeof code!=='string'||!code.trim()||code.length>4000)throw Error('Código de login inválido.');await this.request(await this.start(),'POST','/api/integration/openai/connect/oauth/'+this.attempt.id+'/complete',{body:{code:code.trim()}});return this.poll();}
 async cancel(){const attempt=this.attempt;this.attempt=null;if(attempt&&this.lease)await this.request(this.lease,'DELETE','/api/integration/openai/connect/oauth/'+attempt.id).catch(()=>{});}
 async credentials(modelId){const status=await this.status();if(!status.connected)throw Error('Entre com sua conta em IA · Fórmulas → ChatGPT.');const selected=status.models.find(m=>m.id===modelId);if(!selected)throw Error('Selecione um modelo com suporte a imagens no painel IA · Fórmulas.');return {transport:'chatgpt',lease:await this.start(),modelRef:{id:selected.id,providerID:selected.providerID,...(selected.variant?{variant:selected.variant}:{})}};}
 close(){this.closed=true;this.attempt=null;this.lease=null;const child=this.child;this.child=null;if(child)child.kill();}
}
async function transcribeChatGpt(image,{lease,modelRef,signal,requestImpl=request}={}){
 imageSize(image);if(modelRef?.providerID!=='openai')throw Error('Modelo de login inválido.');
 let session;
 try{
  const created=await requestImpl(lease,'POST','/api/session',{body:{title:'Conversão de fórmula',model:modelRef,permissions:[{action:'*',resource:'*',effect:'deny'}]},signal});session=created.data?.id;
  if(!/^ses_[A-Za-z0-9_-]{1,120}$/.test(session))throw Error('Sessão de conversão inválida.');
  const route='/api/session/'+session;
  const sentAt=Date.now();
  await requestImpl(lease,'POST',route+'/prompt',{body:{text:PROMPT+' Responda exatamente um objeto JSON com as chaves status e latex. Exemplo: {"status":"formula","latex":"x=1"}.',files:[{uri:'data:image/png;base64,'+image.toString('base64')}],resume:true},signal});
  for(;;){
   signal?.throwIfAborted();const messages=await requestImpl(lease,'GET',route+'/message?limit=50&order=desc',{signal});const list=messages.data||[];
   const idle=list.find(m=>m.type==='idle'&&m.time?.created>=sentAt);if(idle){
    if(idle.outcome!=='succeeded')throw Error('O ChatGPT não concluiu a leitura. Confira sua conexão e os limites do plano.');
    const assistant=list.find(m=>m.type==='assistant'&&m.finish==='stop'&&m.time?.completed);if(!assistant)throw Error('O ChatGPT não entregou uma transcrição completa.');
    let text=(assistant.content||[]).filter(p=>p.type==='text').map(p=>p.text).join('').trim();if(text.length>20000)throw Error('Transcrição muito longa.');
    text=text.replace(/^```(?:json)?\s*([\s\S]*?)\s*```$/,'$1');
    return parseResponse({status:'completed',output:[{type:'message',role:'assistant',content:[{type:'output_text',text}]}]});
   }
   await wait(300);
  }
 }finally{if(session){await requestImpl(lease,'POST','/api/session/'+session+'/interrupt',{timeout:3000}).catch(()=>{});await requestImpl(lease,'DELETE','/api/session/'+session,{timeout:3000}).catch(()=>{});}}
}
async function connectionCredentials(settings,chatgpt){const choice=await settings.status();return choice.connection==='api'?settings.credentials():chatgpt.credentials(choice.loginModel);}
module.exports={ChatGptConnection,request,localUrl,visionModels,oauthConnected,transcribeChatGpt,connectionCredentials,connectionEnv};
