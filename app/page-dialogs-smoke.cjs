// End-to-end checks use actual GTK windows/choosers and the isolated QA inbox.
const fs=require('node:fs/promises');
const path=require('node:path');
const {screen}=require('electron');
const delay=ms=>new Promise(resolve=>setTimeout(resolve,ms));
function ini(text){let section;const result={};for(const line of text.split(/\r?\n/)){const head=/^\[(.*)\]$/.exec(line);if(head){section=result[head[1]]={};continue;}const pair=/^([^=]+)=(.*)$/.exec(line);if(pair&&section)section[pair[1]]=pair[2];}return result;}
module.exports=async({window,workspace})=>{
  const qa=process.env.XOURNAL_WORKSPACE_QA;
  const report={checks:{},snapshots:{},failures:[]};
  const state=async()=>ini(await fs.readFile(path.join(workspace.inbox,'state.ini'),'utf8'));
  const panel=async()=>ini(await fs.readFile(path.join(qa,'page-state.ini'),'utf8')).panel;
  const dialogs=state=>Object.entries(state).filter(([key])=>/^dialog\d+$/.test(key)).map(([,value])=>value);
  const wait=async(fn,label,timeout=12000)=>{const until=Date.now()+timeout;let last;while(Date.now()<until){try{last=await fn();if(last)return last;}catch{}await delay(80);}throw new Error('Timeout: '+label);};
  const command=async value=>{await workspace.command('.qa','page:'+value);await delay(200);};
  const check=(label,passed)=>{report.checks[label]=!!passed;if(!passed)report.failures.push(label);};
  try{
    await window.webContents.executeJavaScript('window.panelReady');
    await workspace.open(path.join(qa,'Aba-A.xopp'));window.webContents.send('workspace:event',{type:'show'});await delay(700);
    await command('show');await wait(async()=>dialogs(await state()).some(d=>d.title==='Configurações de Página'&&d.visible==='true'),'configurações visíveis');
    report.snapshots.panelOpened=await state();
    await command('choose');await wait(async()=>dialogs(await state()).some(d=>/Importar modelo/.test(d.title)),'seletor criado');
    const chooserState=await state();report.snapshots.chooserOpened=chooserState;
    const chooser=dialogs(chooserState).find(d=>/Importar modelo/.test(d.title));check('chooserVisible',chooser.visible==='true');check('chooserModal',chooser.modal==='true');
    await command('state');check('chooserOwnsModalGrab',(await panel()).chooserGrab==='true');
    await command('folder:'+path.dirname(qa));await wait(async()=>{await command('state');return path.resolve((await panel()).folder||'.').toLowerCase()===path.resolve(path.dirname(qa)).toLowerCase();},'navegação para a pasta superior');
    await command('folder:'+qa);await wait(async()=>{await command('state');return path.resolve((await panel()).folder||'.').toLowerCase()===path.resolve(qa).toLowerCase();},'retorno à pasta de imagens');check('folderNavigation',true);
    for(const filename of ['modelo-teste.png','modelo-teste.jpg']){
      await command('select:'+path.join(qa,filename));
      await wait(async()=>{await command('state');return (await panel()).chosen?.endsWith(filename);},'arquivo selecionado');
      await command('accept');await wait(async()=>{const value=await panel();return value.importing==='false'&&value.status.includes('Modelo salvo');},'imagem importada');
      const models=path.join(workspace.profile,'config/xournalpp/user-page-templates');const entries=await fs.readdir(models);const completed=[];for(const entry of entries){if(await fs.access(path.join(models,entry,'metadata.ini')).then(()=>true,()=>false))completed.push(entry);}
      check(filename.endsWith('.png')?'pngImported':'jpegImported',completed.length>=(filename.endsWith('.png')?1:2));
      if(filename.endsWith('.png'))await command('choose');
    }
    await command('apply');let applied=await panel();check('imageApplied',applied.imageBackground==='true');check('dimensionsPreserved',Math.abs(Number(applied.width)-595.2756)<.01&&Math.abs(Number(applied.height)-841.8898)<.01);
    await command('delete');await command('delete-cancel');check('deleteCancelPreservesModels',(await panel()).models==='2');
    await command('delete');await command('delete-confirm');check('deleteRemovesSelectedModel',(await panel()).models==='1');check('deletePreservesAppliedImage',(await panel()).imageBackground==='true');check('deletePreservesOriginal',await fs.access(path.join(qa,'modelo-teste.png')).then(()=>true,()=>false));
    // Keep the actual modal panel open while the owner crosses display bounds.
    const initial=window.getBounds();const displays=screen.getAllDisplays();const moves=[{x:initial.x+45,y:initial.y+25}];
    for(const display of displays){moves.push({x:display.workArea.x+40,y:display.workArea.y+35});}
    for(let i=0;i<moves.length;++i){window.setBounds({...moves[i],width:1000-i*30,height:730});await delay(700);const value=await state();report.snapshots['move'+i]=value;const modal=dialogs(value).find(d=>d.title==='Configurações de Página');check('modalVisibleAfterMove'+i,!!modal&&modal.visible==='true');}
    await command('choose');await delay(400);window.setPosition(initial.x+60,initial.y+40);await delay(700);const withChooser=await state();report.snapshots.chooserMoved=withChooser;check('chooserSurvivesMove',dialogs(withChooser).some(d=>/Importar modelo/.test(d.title)&&d.visible==='true'));await command('cancel');await command('close');
    window.setBounds(initial);await delay(500);check('editorUsableAfterDialogs',(await state()).window0?.visible==='true');
    // An edited disposable document may be left open for visual review.
    report.complete=true;
  }catch(error){report.error=error.message;report.failures.push(error.message);}
  await fs.writeFile(path.join(qa,'page-dialogs-report.json'),JSON.stringify(report,null,2));
  console.log(JSON.stringify(report));
};
