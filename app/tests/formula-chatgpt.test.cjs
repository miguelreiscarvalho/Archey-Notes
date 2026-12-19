const test=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs/promises'),path=require('node:path'),os=require('node:os');
const {ChatGptConnection,localUrl,visionModels,oauthConnected,transcribeChatGpt,connectionCredentials,connectionEnv}=require('../formula-chatgpt.cjs');
const image=()=>{const b=Buffer.alloc(24);Buffer.from([137,80,78,71,13,10,26,10]).copy(b);b.writeUInt32BE(120,16);b.writeUInt32BE(60,20);return b;};
const lease={baseUrl:'http://127.0.0.1:1234',password:'local-session-test'};
test('only local server addresses are accepted; model picker requires enabled OpenAI image support',()=>{
 for(const url of ['https://remote.test','http://localhost:1234','http://user:pass@127.0.0.1:1234','http://127.0.0.1:1234/other'])assert.throws(()=>localUrl(url));
 assert.equal(localUrl(lease.baseUrl),lease.baseUrl);
 const m={id:'m',name:'Image model',providerID:'openai',enabled:true,capabilities:{input:['text','image']},variants:[{id:'low'}]};assert.equal(visionModels({data:[m,{...m,providerID:'other'},{...m,enabled:false},{...m,status:'deprecated'},{...m,capabilities:{input:['text']}}]}).length,1);
 assert.equal(oauthConnected({connections:[{type:'credential',method:'oauth'}]}),true);assert.equal(oauthConnected({connections:[{type:'credential',method:'key'}]}),false);assert.equal(oauthConnected({connections:[{type:'credential',method:'oauth',status:{status:'needs_auth'}}]}),false);
});
test('subscription mode never falls back to a paid API key, including login failure',async()=>{
 let keys=0;const settings={status:async()=>({connection:'chatgpt',loginModel:'m'}),credentials:async()=>{keys++;return {apiKey:'test'};}};
 await assert.rejects(connectionCredentials(settings,{credentials:async()=>{throw Error('login required');}}),/login required/);assert.equal(keys,0);
 assert.deepEqual(await connectionCredentials({...settings,status:async()=>({connection:'api'})},{}),{apiKey:'test'});assert.equal(keys,1);
});
test('isolated server environment discards inherited keys and foreign config without changing HOME',()=>{
 const env=connectionEnv({HOME:'home',OPENAI_API_KEY:'secret',OPENCODE_AUTH_JSON:'secret',OPENCODE_CONFIG:'other-app',CODEX_HOME:'other-app',OPENAI_BASE_URL:'remote'},'/archey/private','local-password');
 assert.equal(env.HOME,'home');assert.equal(env.OPENAI_API_KEY,undefined);assert.equal(env.OPENCODE_AUTH_JSON,undefined);assert.equal(env.OPENCODE_CONFIG,undefined);assert.equal(env.CODEX_HOME,undefined);assert.equal(env.OPENAI_BASE_URL,undefined);assert.equal(env.XDG_DATA_HOME,path.join('/archey/private','data'));assert.equal(env.OPENCODE_SERVER_PASSWORD,'local-password');
});
test('OAuth poll supports both 2.2.4 raw responses and wrapped responses',async()=>{
 for(const payload of [{status:'complete'},{data:{status:'complete'}}]){const host=new ChatGptConnection('/unused',{requestImpl:async()=>payload});host.start=async()=>lease;host.attempt={id:'attempt_1',mode:'auto',expires:Date.now()+10000};assert.equal((await host.poll()).status,'complete');assert.equal(host.attempt,null);}
});
test('closing during binary discovery never starts an orphan server',async()=>{
 let spawned=false;const host=new ChatGptConnection('/unused',{spawnImpl:()=>{spawned=true;}});host.findBinary=async()=>{await new Promise(r=>setTimeout(r,10));return '/unused/binary';};const pending=host.start();host.close();await assert.rejects(pending,/encerrado/);assert.equal(spawned,false);
});
test('OAuth opens only provider-authorized HTTPS URLs and never exposes tokens or server password',async()=>{
 let opened='',sent;const host=new ChatGptConnection('/unused',{openExternal:async url=>{opened=url;},requestImpl:async(_lease,method,route,options)=>{
  if(method==='GET')return {data:[{id:'openai',methods:[{type:'key'},{id:'chatgpt-token-sharing',type:'oauth',label:'Sign in with ChatGPT'}]}]};
  sent={route,body:options.body};return {data:{attemptID:'attempt_1',url:'https://auth.openai.com/authorize?test=1',mode:'auto',instructions:'Complete login'}};
 }});host.start=async()=>lease;const result=await host.login();assert.equal(opened.startsWith('https://auth.openai.com'),true);assert.deepEqual(sent.body,{methodID:'chatgpt-token-sharing'});assert.equal(result.password,undefined);assert.equal(result.url,undefined);
 const malicious=new ChatGptConnection('/unused',{openExternal:()=>{throw Error('must not open');},requestImpl:async(_l,m)=>m==='GET'?{data:[{id:'openai',methods:[{id:'chatgpt-token-sharing',type:'oauth'}]}]}:{data:{attemptID:'attempt_1',url:'https://attacker.test',mode:'auto'}}});malicious.start=async()=>lease;await assert.rejects(malicious.login(),/não autorizado/);
});
test('one isolated image session, strict permissions, JSON-only result, cleanup and no API endpoint',async()=>{
 const calls=[];const requestImpl=async(_lease,method,route,options={})=>{calls.push({method,route,body:options.body});
  if(route==='/api/session')return {data:{id:'ses_test'}};
  if(route.endsWith('/prompt')){assert.equal(options.body.files.length,1);assert.match(options.body.files[0].uri,/^data:image\/png;base64,/);return {};}
  if(route.includes('/message'))return {data:[{type:'idle',outcome:'succeeded',time:{created:Date.now()+100}},{type:'assistant',finish:'stop',time:{completed:Date.now()},content:[{type:'text',text:'```json\n{"status":"formula","latex":"x=1"}\n```'}]}]};
  return {};
 };
 const result=await transcribeChatGpt(image(),{lease,modelRef:{id:'m',providerID:'openai'},signal:new AbortController().signal,requestImpl});assert.equal(result.latex,'x=1');assert.deepEqual(calls[0].body.permissions,[{action:'*',resource:'*',effect:'deny'}]);assert.equal(calls.filter(c=>c.route.endsWith('/prompt')).length,1);assert.equal(calls.at(-1).method,'DELETE');
});
test('refusal, ambiguity and cancellation preserve the failure result and close only the created session',async()=>{
 for(const scenario of ['ambiguous','failed','cancel']){
  const controller=new AbortController();const calls=[];const requestImpl=async(_l,method,route)=>{calls.push({method,route});if(route==='/api/session')return {data:{id:'ses_test'}};if(route.endsWith('/prompt')){if(scenario==='cancel')controller.abort();return {};}
   if(route.includes('/message'))return {data:[{type:'idle',outcome:scenario==='failed'?'failed':'succeeded',time:{created:Date.now()+100}},{type:'assistant',finish:'stop',time:{completed:Date.now()},content:[{type:'text',text:'{"status":"ambiguous","latex":""}'}]}]};return {};};
  const pending=transcribeChatGpt(image(),{lease,modelRef:{id:'m',providerID:'openai'},signal:controller.signal,requestImpl});if(scenario==='ambiguous')assert.equal((await pending).status,'ambiguous');else await assert.rejects(pending);assert.equal(calls.at(-1).method,'DELETE');
 }
});
test('real OpenCode starts with an Archey-only profile and no inherited connection', {skip:process.env.ARCHEY_TEST_OPENCODE!=='1'},async t=>{
 const root=await fs.mkdtemp(path.join(os.tmpdir(),'archey-login-service-'));const host=new ChatGptConnection(root,{binary:path.join(os.homedir(),'.opencode','bin','opencode.exe'),openExternal:async()=>{throw Error('No browser in isolated test');}});t.after(()=>host.close());
 const status=await host.status();assert.equal(status.connected,false);assert.deepEqual(status.models,[]);
 const session=await host.request(await host.start(),'POST','/api/session',{body:{title:'Local protocol test',permissions:[{action:'*',resource:'*',effect:'deny'}]}});assert.match(session.data.id,/^ses_/);
 await host.request(await host.start(),'DELETE','/api/session/'+session.data.id);
 assert.equal((await fs.stat(path.join(root,'chatgpt-connection','data'))).isDirectory(),true);
 // The temporary isolated profile is retained for diagnosis, never touches Mesa/global auth.
});
