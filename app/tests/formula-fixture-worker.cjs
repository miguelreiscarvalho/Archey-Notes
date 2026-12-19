// QA transport only: exercises the production worker without a key or network.
const {workerData}=require('node:worker_threads');
const assert=require('node:assert/strict');
global.fetch=async(url,options)=>{
  if(workerData.qaTransport==='chatgpt'){
    const route=new URL(url).pathname;assert.equal(new URL(url).hostname,'127.0.0.1');
    if(route==='/api/session'){assert.deepEqual(JSON.parse(options.body).permissions,[{action:'*',resource:'*',effect:'deny'}]);return new Response(JSON.stringify({data:{id:'ses_qa'}}));}
    if(route.endsWith('/prompt')){const body=JSON.parse(options.body);assert.match(body.files[0].uri,/^data:image\/png;base64,/);await new Promise((resolve,reject)=>{const timer=setTimeout(resolve,700);options.signal.addEventListener('abort',()=>{clearTimeout(timer);reject(Error('aborted'));},{once:true});});return new Response('{}');}
    if(route.endsWith('/message')){const status=workerData.qaCase||'formula';return new Response(JSON.stringify({data:[{type:'idle',time:{created:Date.now()+100},outcome:status==='error'?'failed':'succeeded'},{type:'assistant',finish:'stop',time:{completed:Date.now()},content:[{type:'text',text:JSON.stringify({status,latex:status==='formula'?'x^{2}+1=2':''})}]}]}));}
    if(route.endsWith('/interrupt')||options.method==='DELETE')return new Response(null,{status:204});
    throw Error('Unexpected login route');
  }
  assert.equal(url,'https://api.openai.com/v1/responses');
  const body=JSON.parse(options.body);assert.equal(body.input[0].content[1].type,'input_image');assert.equal(body.store,false);
  await new Promise((resolve,reject)=>{const timer=setTimeout(resolve,700);options.signal.addEventListener('abort',()=>{clearTimeout(timer);reject(Error('aborted'));},{once:true});});
  if(workerData.qaCase==='error')return new Response(JSON.stringify({error:{code:'rate_limit_exceeded',type:'rate_limit_error',message:'QA rate limit'}}),{status:429});
  const status=workerData.qaCase||'formula';
  return new Response(JSON.stringify({status:'completed',output:[{type:'message',role:'assistant',content:[{type:'output_text',text:JSON.stringify({status,latex:status==='formula'?'x^{2}+1=2':''})}]}]}));
};
require('../formula-worker.cjs');
