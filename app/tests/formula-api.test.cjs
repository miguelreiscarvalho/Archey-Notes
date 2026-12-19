const test=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs/promises');
const os=require('node:os');
const path=require('node:path');
const {EventEmitter}=require('node:events');
const {randomUUID}=require('node:crypto');
const {requestBody,parseResponse,transcribe,validLatex}=require('../formula-api.cjs');
const {FormulaSettings}=require('../formula-settings.cjs');
const {FormulaBridge,publish}=require('../formula-bridge.cjs');
const image=()=>{const b=Buffer.alloc(24);Buffer.from([137,80,78,71,13,10,26,10]).copy(b);b.writeUInt32BE(120,16);b.writeUInt32BE(60,20);return b;};
const response=value=>({status:'completed',output:[{type:'message',role:'assistant',content:[{type:'output_text',text:JSON.stringify(value)}]}]});
async function fixture(t){const folder=await fs.mkdtemp(path.join(os.tmpdir(),'archey-api-test-'));t.after(()=>fs.rm(folder,{recursive:true,force:true}));return folder;}
test('one image-only stateless request, short transcription prompt, fixed endpoint and no tools',async()=>{
  const body=requestBody(image());assert.equal(body.store,false);assert.equal(body.input.length,1);assert.equal(body.input[0].content[1].detail,'high');assert.equal(body.tools,undefined);assert.equal(body.text.format.strict,true);assert.equal(body.previous_response_id,undefined);
  let calls=0;const result=await transcribe(image(),{apiKey:'unit-test-only',fetchImpl:async(url,init)=>{calls++;assert.equal(url,'https://api.openai.com/v1/responses');assert.equal(init.headers.Authorization,'Bearer unit-test-only');assert.equal(init.redirect,'error');return new Response(JSON.stringify(response({status:'formula',latex:'x=1'})));}});
  assert.equal(calls,1);assert.equal(result.latex,'x=1');
});
test('keeps critical mathematical symbols without algebraic correction',()=>{
  const latex=String.raw`x=\frac{-b\pm\sqrt{b^{2}-4ac}}{2a}`;
  assert.equal(parseResponse(response({status:'formula',latex})).latex,latex);
  for(const latex of ['x=','$$x=1$$',String.raw`\input{secret}`,String.raw`\write18{command}`,String.raw`^^5cinput{secret}`,String.raw`\begin{document}x=1\end{document}`,String.raw`\frac{}{a}`])assert.equal(validLatex(latex),false,latex);
});
test('no formula, ambiguity, refusal, truncation and malformed JSON never become formulas',()=>{
  for(const status of ['no_formula','ambiguous'])assert.equal(parseResponse(response({status,latex:''})).status,status);
  assert.throws(()=>parseResponse(response({status:'ambiguous',latex:'x=1'})));
  assert.throws(()=>parseResponse({status:'incomplete',output:[]}));
  assert.throws(()=>parseResponse({status:'completed',output:[{type:'message',role:'assistant',content:[{type:'refusal'}]}]}));
  assert.throws(()=>parseResponse(response({status:'formula',latex:'x=1',extra:'text'})));
});
test('API errors do not echo keys or remote response bodies; no automatic retries',async()=>{
  for(const code of [401,403,404,429,500]){let calls=0;await assert.rejects(transcribe(image(),{apiKey:'secret-sentinel',fetchImpl:async()=>{calls++;return new Response('secret-sentinel',{status:code});}}),error=>!error.message.includes('secret-sentinel'));assert.equal(calls,1);}
  await assert.rejects(transcribe(image(),{apiKey:'test',signal:AbortSignal.abort(),fetchImpl:async()=>{throw Error('network');}}),/cancelada/);
  await assert.rejects(transcribe(image(),{}),/Configure/);
});
test('bad images and oversized responses are bounded',async()=>{
  assert.throws(()=>requestBody(Buffer.from('not png')));assert.throws(()=>requestBody(image(),'bad/model'));
  await assert.rejects(transcribe(image(),{apiKey:'test',fetchImpl:async()=>new Response('x'.repeat(256001))}),/limite/);
});
test('429 distinguishes request rates, unavailable quota, credit balance and project or organization caps',async()=>{
  const cases=[['rate_limit_exceeded',/temporário/],['slow_down',/frequência/],['insufficient_quota',/não confirma saldo zerado/],['credit_balance_exhausted',/créditos/],['project_spend_limit_exceeded',/teto de gastos do projeto/],['organization_spend_limit_exceeded',/teto de gastos da organização/],['organization_usage_limit_exceeded',/limite de uso aprovado/]];
  for(const [code,expected] of cases){
    await assert.rejects(transcribe(image(),{apiKey:'key-sentinel',fetchImpl:async()=>new Response(JSON.stringify({error:{code,type:'insufficient_quota',message:'never-store-key-sentinel'}}),{status:429,headers:{'retry-after':'20'}})}),error=>{
      assert.match(error.message,expected);assert.equal(error.apiError.code,code);assert.equal(error.apiError.status,429);assert.equal(error.apiError.retryAfterSeconds,20);assert.doesNotMatch(JSON.stringify(error.apiError),/key-sentinel/);assert.doesNotMatch(error.message,/key-sentinel/);return true;
    });
  }
});
test('unknown provider codes and unsafe messages are discarded; diagnostic keeps only safe fields',async()=>{
  await assert.rejects(transcribe(image(),{apiKey:'secret-sentinel',fetchImpl:async()=>new Response(JSON.stringify({error:{code:'secret-sentinel',type:'secret-sentinel',message:'secret-sentinel'}}),{status:429})}),error=>{
    assert.match(error.message,/saldo não foi confirmado/);assert.deepEqual(error.apiError,{status:429,code:null,type:null,retryAfterSeconds:null});return true;
  });
});
test('writes a credential-free API diagnostic alongside the native error',async t=>{
  const folder=await fixture(t);await publish(folder,{status:'error',message:'Limite temporário.',apiError:{status:429,code:'rate_limit_exceeded',type:'rate_limit_error',retryAfterSeconds:10}});
  const diagnostic=JSON.parse(await fs.readFile(path.join(folder,'api-error.json'),'utf8'));assert.equal(diagnostic.code,'rate_limit_exceeded');assert.equal(diagnostic.status,429);
  assert.match(await fs.readFile(path.join(folder,'result.ini'),'utf8'),/status=error/);
});
test('settings expose no credential, preserve the stored key, and support deletion',async t=>{
  const folder=await fixture(t);const settings=new FormulaSettings(folder,{isAsyncEncryptionAvailable:async()=>true,encryptStringAsync:async s=>Buffer.from('encrypted:'+s),decryptStringAsync:async b=>({result:b.toString().slice(10)})});
  assert.equal((await settings.status()).configured,false);
  const status=await settings.save({model:'gpt-6.2-sol',apiKey:'test-key'});assert.equal(status.apiKey,undefined);assert.equal(status.key,undefined);
  await settings.save({model:'custom-model',apiKey:''});assert.deepEqual(await settings.credentials(),{apiKey:'test-key',model:'custom-model'});
  await settings.save({model:'custom-model',removeKey:true});await assert.rejects(settings.credentials(),/Configure/);
  const unavailable=new FormulaSettings(path.join(folder,'unavailable'),{isAsyncEncryptionAvailable:async()=>false});await assert.rejects(unavailable.save({model:'model',apiKey:'key'}),/indisponível/);
});
test('bridge validates session boundaries, emits one job, publishes native output, respects cancellation',async t=>{
  const root=await fixture(t),session=path.join(root,'temp','xournalpp-123','math'),folder=path.join(session,randomUUID()),inbox=path.join(root,'temp','workspace-qa');
  await fs.mkdir(folder,{recursive:true});await fs.mkdir(inbox);await fs.writeFile(path.join(folder,'ink.png'),image());const name=randomUUID()+'.formula';await fs.writeFile(path.join(inbox,name),folder);
  const workspace=Object.assign(new EventEmitter(),{profile:root,root,child:{pid:123},inbox});let worker;
  const bridge=new FormulaBridge(workspace,{credentials:async()=>({apiKey:'not-saved-to-disk',model:'test'})},{workerFactory:data=>{assert.equal(data.credentials.apiKey,'not-saved-to-disk');worker=Object.assign(new EventEmitter(),{terminate:()=>{}});return worker;}});clearInterval(bridge.timer);t.after(()=>bridge.close());
  await bridge.tick();assert.equal(bridge.active.size,1);assert.equal((await fs.readdir(inbox)).length,0);
  worker.emit('message',{status:'ok',count:1,width:120,height:60,latex:'x=1',pdf:'render-0/formula.pdf'});
  for(let i=0;i<30;i++){if(await fs.access(path.join(folder,'result.ini')).then(()=>true,()=>false))break;await new Promise(r=>setTimeout(r,10));}
  const ini=await fs.readFile(path.join(folder,'result.ini'),'utf8');assert.match(ini,/status=ok/);assert.match(ini,/tex64=eD0x/);assert.doesNotMatch(ini,/not-saved/);
  await fs.writeFile(path.join(folder,'cancel'),'cancel');await publish(folder,{status:'error',message:'should not replace'});assert.equal(await fs.readFile(path.join(folder,'result.ini'),'utf8'),ini);
  const outside=path.join(inbox,'outside.formula');await fs.writeFile(outside,root);await assert.rejects(bridge.jobFolder(outside),/fora/);
});
