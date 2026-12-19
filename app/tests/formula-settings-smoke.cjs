const assert=require('node:assert/strict');
const fs=require('node:fs/promises');
const path=require('node:path');
const delay=ms=>new Promise(r=>setTimeout(r,ms));
module.exports=async({window,workspace,app,formulaSettings})=>{
 const qa=process.env.XOURNAL_WORKSPACE_QA;if(!qa)throw Error('Isolated QA profile required');
 const report={checks:{},failures:[]};
 const check=(name,value)=>{report.checks[name]=!!value;if(!value)report.failures.push(name);};
 try{
  await window.webContents.executeJavaScript('window.panelReady');
  await workspace.setLayout({x:0,y:0,width:1000,height:700,viewportWidth:1100,viewportHeight:780,visible:true});
  await workspace.open(null);
  await window.webContents.executeJavaScript("document.querySelector('#formula-settings-open').click()");
  await delay(700);check('settingsOpenAndEditorHidden',workspace.modalSuspended&&await window.webContents.executeJavaScript("document.querySelector('#formula-settings-dialog').open"));
  check('loginIsDefault',await window.webContents.executeJavaScript("document.querySelector('#formula-connection').value==='chatgpt'"));
  await window.webContents.executeJavaScript("document.querySelector('#formula-connection').value='api';document.querySelector('#formula-connection').dispatchEvent(new Event('change'))");
  await window.webContents.executeJavaScript("document.querySelector('#formula-key').value='qa-placeholder-not-a-real-key';document.querySelector('#formula-settings-form').requestSubmit()");
  await delay(700);const status=await formulaSettings.status();check('keySavedWithRealOSProtection',status.configured);
  check('credentialRoundTrip', (await formulaSettings.credentials()).apiKey==='qa-placeholder-not-a-real-key');
  const disk=await fs.readFile(formulaSettings.file,'utf8');check('noPlaintextKeyOnDisk',!disk.includes('qa-placeholder-not-a-real-key'));
  check('passwordClearedAfterSave',await window.webContents.executeJavaScript("document.querySelector('#formula-key').value===''") );
  const screenshot=await window.webContents.capturePage();await fs.writeFile(path.join(qa,'settings.png'),screenshot.toPNG());
  await window.webContents.executeJavaScript("document.querySelector('#formula-key-remove').click()");await delay(500);check('keyDeletionWorks',!(await formulaSettings.status()).configured);
  await window.webContents.executeJavaScript("document.querySelector('#formula-settings-dialog').close()");await delay(500);check('editorRestoredAfterModal',workspace.modalSuspended===false);
 }catch(error){report.failures.push(error.stack);}
 await fs.writeFile(path.join(qa,'settings-report.json'),JSON.stringify(report,null,2));console.log(JSON.stringify(report));
 if(workspace.child){workspace.once('closed',()=>{window.destroy();app.quit();});workspace.close();}else app.quit();
};
