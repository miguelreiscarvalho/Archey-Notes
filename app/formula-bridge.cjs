'use strict';
const fs=require('node:fs/promises');
const path=require('node:path');
const {Worker}=require('node:worker_threads');
async function publish(folder,result){
  if(await fs.access(path.join(folder,'cancel')).then(()=>true,()=>false))return;
  if(result.apiError){
    await fs.writeFile(path.join(folder,'api-error.json'),JSON.stringify(result.apiError,null,2),'utf8');
  }
  let ini='[result]\nstatus='+result.status+'\ncount='+(result.count||0)+'\n';
  if(result.message)ini+='message64='+Buffer.from(result.message).toString('base64')+'\n';
  if(result.status==='ok')ini+='\n[formula0]\nx=0\ny=0\nwidth='+result.width+'\nheight='+result.height+'\ntex64='+Buffer.from(result.latex).toString('base64')+'\npdf='+result.pdf+'\n';
  await fs.writeFile(path.join(folder,'result.tmp'),ini,'utf8');await fs.rename(path.join(folder,'result.tmp'),path.join(folder,'result.ini'));
}
class FormulaBridge {
  constructor(workspace,settings,{workerFactory=data=>new Worker(path.join(__dirname,'formula-worker.cjs'),{workerData:data})}={}){
    this.workspace=workspace;this.settings=settings;this.workerFactory=workerFactory;this.active=new Map();this.reading=false;
    this.timer=setInterval(()=>this.tick().catch(()=>{}),100);this.timer.unref();
    workspace.on('closed',()=>this.stopWorkers());
  }
  async jobFolder(file){
    const root=path.join(this.workspace.profile,'temp','xournalpp-'+this.workspace.child.pid,'math');
    const folder=await fs.realpath((await fs.readFile(file,'utf8')).trim());const boundary=await fs.realpath(root);
    const relative=path.relative(boundary,folder);
    if(!/^[a-f0-9-]{36}$/i.test(relative)||path.dirname(relative)!=='.')throw Error('Recorte fora da sessão do editor.');
    const ink=await fs.lstat(path.join(folder,'ink.png'));if(!ink.isFile()||ink.isSymbolicLink()||ink.size>8*1024*1024)throw Error('Recorte inválido.');
    return folder;
  }
  async tick(){
    if(this.reading||!this.workspace.child||!this.workspace.inbox)return;
    this.reading=true;
    try{
      for(const [worker,state] of this.active){if(Date.now()-state.started>80000){await publish(state.folder,{status:'error',message:'Tempo limite na conversão.'});worker.terminate();this.active.delete(worker);}}
      for(const name of await fs.readdir(this.workspace.inbox)){
        if(!/^[a-f0-9-]{36}\.formula$/i.test(name)||this.active.size>=2)continue;
        const file=path.join(this.workspace.inbox,name);let folder;
        try{folder=await this.jobFolder(file);}finally{await fs.unlink(file).catch(()=>{});}
        if(await fs.access(path.join(folder,'cancel')).then(()=>true,()=>false))continue;
        let credentials;try{credentials=await this.settings.credentials();}catch(error){await publish(folder,{status:'error',message:error.message});continue;}
        const worker=this.workerFactory({folder,root:this.workspace.root,credentials});
        this.active.set(worker,{folder,started:Date.now()});let answered=false;
        worker.once('message',result=>{answered=true;publish(folder,result).catch(()=>{}).finally(()=>this.active.delete(worker));});
        worker.once('error',()=>{answered=true;this.active.delete(worker);publish(folder,{status:'error',message:'Falha no serviço de conversão. Manuscrito preservado.'}).catch(()=>{});});
        worker.once('exit',()=>{this.active.delete(worker);if(!answered)publish(folder,{status:'error',message:'Conversão interrompida. Manuscrito preservado.'}).catch(()=>{});});
      }
    }finally{this.reading=false;}
  }
  stopWorkers(){for(const worker of this.active.keys())worker.terminate();this.active.clear();}
  close(){clearInterval(this.timer);this.stopWorkers();}
}
module.exports={FormulaBridge,publish};
