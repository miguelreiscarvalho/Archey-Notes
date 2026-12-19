'use strict';
const fs=require('node:fs/promises');
const path=require('node:path');
const {execFile}=require('node:child_process');
const {editorExecutable}=require('./editor-runtime.cjs');

function parseStyles(text){
  const sections=[];let current;
  for(const line of text.split(/\r?\n/)){
    if(/^\[/.test(line)){current={id:line.slice(1,-1)};sections.push(current);continue;}
    const match=/^([^=]+)=(.*)$/.exec(line);if(current&&match)current[match[1]]=match[2];
  }
  return sections.filter(s=>['plain','ruled','lined','graph','dotted','isograph','isodotted','staves'].includes(s.format)).map(s=>({id:s.id,name:s['name[pt_BR]']||s.name,format:s.format,config:s.config||''}));
}
class PageSettings{
  constructor(root,profile=path.join(root,'profile')){this.root=root;this.profile=profile;this.directory=path.join(profile,'config/xournalpp/user-page-templates');}
  async catalog(){
    const executable=await editorExecutable(this.root);
    const styles=parseStyles(await fs.readFile(path.join(path.dirname(executable),'../share/xournalpp/ui/pagetemplates.ini'),'utf8'));
    const models=[];
    for(const entry of await fs.readdir(this.directory,{withFileTypes:true}).catch(e=>{if(e.code==='ENOENT')return [];throw e;})){
      if(!entry.isDirectory()||! /^[a-f0-9-]{36}$/i.test(entry.name))continue;
      try{
        const folder=await fs.realpath(path.join(this.directory,entry.name));
        if(path.dirname(folder)!==await fs.realpath(this.directory))continue;
        const text=await fs.readFile(path.join(folder,'metadata.ini'),'utf8');
        const name=/^name=(.*)$/m.exec(text)?.[1]?.trim().replace(/\\n/g,' ').replace(/\\s/g,' ');
        const thumbnail=await fs.readFile(path.join(folder,'thumbnail.png'));
        if(name&&thumbnail.length<1000000)models.push({id:entry.name,name,thumbnail:'data:image/png;base64,'+thumbnail.toString('base64')});
      }catch{} // A partially imported or removed model is not selectable.
    }
    return {styles,models};
  }
  async validate(input){
    if(!input||typeof input!=='object')throw Error('Configure a página.');
    const {width,height,color,styleId,modelId}=input;
    if(!Number.isFinite(width)||!Number.isFinite(height)||width<28.35||height<28.35||width>5669.3||height>5669.3||width/height>20||height/width>20)throw Error('Use dimensões entre 1 e 200 cm e proporção de até 20:1.');
    if(typeof color!=='string'||!/^#[a-f0-9]{6}$/i.test(color))throw Error('Cor de papel inválida.');
    const catalog=await this.catalog();
    if(modelId){
      if(!catalog.models.some(m=>m.id===modelId))throw Error('O modelo foi removido. Atualize a galeria.');
      const file=await fs.realpath(path.join(this.directory,modelId,'image.png'));
      if(path.dirname(file)!==await fs.realpath(path.join(this.directory,modelId)))throw Error('Imagem fora da galeria.');
      if((await fs.stat(file)).size>128*1024*1024)throw Error('Modelo muito grande.');
      return {width,height,color,format:'image',config:'',image:file};
    }
    const style=catalog.styles.find(s=>s.id===styleId);if(!style)throw Error('Escolha um estilo de fundo.');
    return {width,height,color,format:style.format,config:style.config};
  }
  async preview(input){
    const spec=await this.validate(input);
    const executable=path.join(path.dirname(await editorExecutable(this.root)),'xournal-page-preview.exe');
    const temp=path.join(this.profile,'temp');await fs.mkdir(temp,{recursive:true});
    const folder=await fs.mkdtemp(path.join(temp,'page-preview-'));
    try{
      const ini='[page]\n'+Object.entries({...spec,color:parseInt('ff'+spec.color.slice(1),16)}).map(([key,value])=>key+'='+String(value).replace(/\\/g,'\\\\').replace(/\n/g,'\\n')).join('\n')+'\n';
      await fs.writeFile(path.join(folder,'page.ini'),ini);
      await new Promise((resolve,reject)=>execFile(executable,[path.join(folder,'page.ini'),path.join(folder,'preview.png')],{windowsHide:true,shell:false,timeout:10000,maxBuffer:100000},error=>error?reject(Error('Não foi possível gerar a prévia da página.')):resolve()));
      const png=await fs.readFile(path.join(folder,'preview.png'));
      return 'data:image/png;base64,'+png.toString('base64');
    }finally{await fs.rm(folder,{recursive:true,force:true});}
  }
}
module.exports={PageSettings,parseStyles};
