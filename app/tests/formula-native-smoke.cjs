// Never uses the user's profile, notes, credentials or the external API.
const {app,BrowserWindow}=require('electron');
const fs=require('node:fs/promises');
const path=require('node:path');
const {Worker}=require('node:worker_threads');
const {NativeWorkspace}=require('../native-workspace.cjs');
const {FormulaBridge}=require('../formula-bridge.cjs');
const qa=process.env.XOURNAL_WORKSPACE_QA;if(!qa)throw Error('Isolated QA directory required');
app.setPath('userData',path.join(qa,'electron'));
const delay=ms=>new Promise(r=>setTimeout(r,ms));
const parse=text=>Object.fromEntries(text.split(/\r?\n/).filter(l=>l.includes('=')).map(l=>[l.slice(0,l.indexOf('=')),l.slice(l.indexOf('=')+1)]));
app.whenReady().then(async()=>{
 const window=new BrowserWindow({width:1100,height:780,title:'TESTE AUTOMATICO — NAO ESCREVER — API formulas'});
 await window.loadURL('data:text/html,<body>Teste isolado da conversão por API (respostas simuladas, sem rede)</body>');
 const workspace=new NativeWorkspace(process.env.XOURNAL_LAB_ROOT,window,path.join(qa,'profile'));
 let qaCase='formula';
 const qaTransport=process.env.XOURNAL_QA_TRANSPORT==='chatgpt'?'chatgpt':'api';
 const credentials=async()=>qaTransport==='chatgpt'?{transport:'chatgpt',lease:{baseUrl:'http://127.0.0.1:12345',password:'local-qa-not-a-user-token'},modelRef:{id:'qa',providerID:'openai'}}:{apiKey:'qa-placeholder-not-a-key',model:'gpt-6.2-sol'};
 const bridge=new FormulaBridge(workspace,{credentials},{workerFactory:data=>new Worker(path.join(__dirname,'formula-fixture-worker.cjs'),{workerData:{...data,qaCase,qaTransport}})});
 const report={transport:'simulated '+qaTransport+' protocol; real worker, TeX, GTK selection, history and persistence',checks:{},failures:[],states:{}};
 const check=(name,pass)=>{report.checks[name]=!!pass;if(!pass)report.failures.push(name);};
 const state=async()=>{await workspace.command('.qa','math:state');await delay(230);return parse(await fs.readFile(path.join(qa,'math-state.ini'),'utf8'));};
 const wait=async fn=>{const until=Date.now()+30000;while(Date.now()<until){try{const s=await fn();if(s)return s;}catch{}await delay(250);}throw Error('Timeout');};
 try{
  await workspace.setLayout({x:0,y:30,width:1080,height:700,viewportWidth:1100,viewportHeight:750,visible:true});
  await workspace.open(path.join(qa,'fixture.xopp'));const before=await state();check('fixtureInk',before.strokes==='9');
  await workspace.command('.qa','math:rect');await delay(200);await workspace.command('.qa','math:cancel');await delay(1200);const canceled=await state();check('cancelPreservesInk',canceled.strokes===before.strokes&&canceled.formulas==='0');
  await workspace.command('.qa','math:rect');await delay(350);await workspace.setMotionSuspended(true);await delay(1800);await workspace.setMotionSuspended(false);
  const converted=await wait(async()=>{const s=await state();return s.busy==='false'?s:null;});report.states.converted=converted;
  check('convertAfterWindowMotion',converted.formulas==='1'&&converted.strokes==='0');check('exactLatex',converted.latex==='x^{2}+1=2');
  await workspace.command('.qa','math:undo');await delay(400);const undone=await state();check('undoRestoresInk',undone.strokes==='9'&&undone.formulas==='0');
  await workspace.command('.qa','math:redo');await delay(400);const redone=await state();check('redoRestoresFormula',redone.strokes==='0'&&redone.formulas==='1');
  await workspace.command('.qa','math:save');await wait(()=>fs.access(path.join(qa,'saved.xopp')).then(()=>true,()=>false));
  await workspace.open(path.join(qa,'saved.xopp'));await delay(700);const reopened=await state();check('savedEditableLatex',reopened.latex===converted.latex&&reopened.formulas==='1');
  await workspace.open(path.join(qa,'negative.xopp'));await delay(700);const negative=await state();
  for(const mode of ['no_formula','ambiguous','error']){
   qaCase=mode;await workspace.command('.qa','math:rect');await delay(400);const after=await wait(async()=>{const s=await state();return s.busy==='false'?s:null;});report.states[mode]=after;check(mode+'PreservesInk',after.strokes===negative.strokes&&after.formulas==='0');
   if(mode==='error'&&qaTransport==='api')check('rateLimitNotReportedAsEmptyBalance',after.message.includes('temporário')&&!after.message.includes('saldo'));
  }
 }catch(error){report.failures.push(error.stack);}
 await fs.writeFile(path.join(qa,'native-report.json'),JSON.stringify(report,null,2));console.log(JSON.stringify(report));
 bridge.close();workspace.once('closed',()=>{window.destroy();app.quit();});workspace.close();
}).catch(error=>{console.error(error);app.exit(1);});
