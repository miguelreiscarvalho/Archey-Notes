const test=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs/promises');
const os=require('node:os');
const path=require('node:path');
const {PageSettings,parseStyles}=require('../page-settings.cjs');

test('native catalog preserves every ruling variant and its configuration',()=>{
  const entries=parseStyles('[plain]\nname=Plain\nname[pt_BR]=Simples\nformat=plain\n[border]\nname=Grid\nformat=graph\nconfig=m=40,r1=14.17\n');
  assert.equal(entries[0].name,'Simples');assert.equal(entries[1].config,'m=40,r1=14.17');
});
test('validates page settings and shares imported templates without exposing arbitrary files',async t=>{
  const root=await fs.mkdtemp(path.join(os.tmpdir(),'archey-page-'));t.after(()=>fs.rm(root,{recursive:true,force:true}));
  await fs.mkdir(path.join(root,'profile'),{recursive:true});await fs.writeFile(path.join(root,'profile/editor-runtime.json'),JSON.stringify({version:1,executable:'app/native/bin/xournalpp.exe'}));
  await fs.mkdir(path.join(root,'app/native/bin'),{recursive:true});await fs.writeFile(path.join(root,'app/native/bin/xournalpp.exe'),'fixture');
  await fs.mkdir(path.join(root,'app/native/share/xournalpp/ui'),{recursive:true});await fs.writeFile(path.join(root,'app/native/share/xournalpp/ui/pagetemplates.ini'),'[plain]\nname=Plain\nformat=plain\n[border]\nname=Border\nformat=graph\nconfig=m=40\n');
  const service=new PageSettings(root),id='12345678-1234-1234-1234-123456789abc',folder=path.join(service.directory,id);
  await fs.mkdir(folder,{recursive:true});await fs.writeFile(path.join(folder,'metadata.ini'),'[template]\nname=Meu modelo\n');await fs.writeFile(path.join(folder,'thumbnail.png'),'png');await fs.writeFile(path.join(folder,'image.png'),'png');
  const spec={width:595,height:842,color:'#ffffff',styleId:'border'};
  assert.equal((await service.validate(spec)).config,'m=40');assert.equal((await service.catalog()).models[0].name,'Meu modelo');
  assert.equal((await service.validate({...spec,modelId:id})).image,path.join(folder,'image.png'));
  for(const input of [{...spec,width:NaN},{...spec,height:0},{...spec,color:'red'},{...spec,styleId:'missing'},{...spec,modelId:'../secret'}])await assert.rejects(service.validate(input));
  await fs.rm(folder,{recursive:true});await assert.rejects(service.validate({...spec,modelId:id}),/removido/);
});
