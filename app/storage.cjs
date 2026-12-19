const fs = require('node:fs/promises');
const path = require('node:path');
const { randomUUID } = require('node:crypto');
const { execFile } = require('node:child_process');
const { promisify } = require('node:util');
const execute = promisify(execFile);

function semesterName(value) {
  if (typeof value !== 'string' || !value.trim() || value.trim().length > 80 || /[<>:"/\\|?*\u0000-\u001f]/.test(value) || /[. ]$/.test(value) || /^(con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$)/i.test(value)) throw new Error('Use um nome de semestre válido, com até 80 caracteres.');
  return value.trim();
}
class Storage {
  constructor(root) { this.root=root; this.filename=path.join(root,'profile/study-storage.json'); }
  async read() {
    let config;
    try { config=JSON.parse((await fs.readFile(this.filename,'utf8')).replace(/^\uFEFF/,'')); }
    catch(error) { if(error.code!=='ENOENT')throw new Error('Configuração de armazenamento inválida. Os arquivos foram preservados.');
      return {version:1,basePath:path.join(this.root,'documents'),activeSemesterId:'legacy',semesters:[{id:'legacy',name:'Biblioteca atual',directory:path.join(this.root,'documents'),legacy:true}]}; }
    if(config.version!==1 || !path.isAbsolute(config.basePath||'') || !Array.isArray(config.semesters) || !config.semesters.length)throw new Error('Configuração de armazenamento inválida.');
    const ids=new Set();
    for(const item of config.semesters){ semesterName(item.name); if(typeof item.id!=='string'||!item.id||ids.has(item.id)||!path.isAbsolute(item.directory||''))throw new Error('Semestre inválido na configuração.'); ids.add(item.id); }
    if(!ids.has(config.activeSemesterId))throw new Error('Semestre ativo inválido.');
    return config;
  }
  async current() {
    const config=await this.read(), semester=config.semesters.find(s=>s.id===config.activeSemesterId);
    return {...semester,basePath:config.basePath,catalogPath:semester.legacy?path.join(this.root,'profile/study-library/catalog.json'):path.join(semester.directory,'.archey/catalog.json')};
  }
  async snapshot() { const config=await this.read();return {...config,activeDirectory:(await this.current()).directory}; }
  async locked(callback) {
    await fs.mkdir(path.dirname(this.filename),{recursive:true});
    let lock;
    try {lock=await fs.open(this.filename+'.lock','wx');}
    catch(error){if(error.code==='EEXIST')throw new Error('O armazenamento está sendo atualizado. Aguarde.');throw error;}
    try{return await callback();}finally{await lock.close();await fs.unlink(this.filename+'.lock');}
  }
  async write(config) {
    const backup=path.join(this.root,'backups/storage-config');await fs.mkdir(backup,{recursive:true});
    try{await fs.copyFile(this.filename,path.join(backup,Date.now()+'-'+randomUUID()+'.json'));}catch(error){if(error.code!=='ENOENT')throw error;}
    const temp=this.filename+'.'+randomUUID()+'.tmp';
    try{await fs.writeFile(temp,JSON.stringify(config,null,2),{flag:'wx'});await fs.rename(temp,this.filename);}finally{await fs.unlink(temp).catch(()=>{});}
  }
  async select(id) {return this.locked(async()=>{const config=await this.read();const semester=config.semesters.find(s=>s.id===id);if(!semester)throw new Error('Semestre não encontrado.');if(!(await fs.stat(semester.directory)).isDirectory())throw new Error('A pasta do semestre não está disponível.');config.activeSemesterId=id;await this.write(config);return true;});}
  async create(name) {return this.locked(async()=>{
    name=semesterName(name);const config=await this.read();
    if(config.semesters.some(s=>s.name.toLocaleLowerCase('pt-BR')===name.toLocaleLowerCase('pt-BR')))throw new Error('Esse semestre já existe.');
    if(config.semesters.some(s=>s.legacy))throw new Error('Escolha primeiro a pasta da biblioteca para organizar os semestres.');
    let directory;
    for(let n=1;n<=1000;n++){directory=path.join(config.basePath,name+(n===1?'':` (${n})`));try{await fs.mkdir(directory);break;}catch(error){if(error.code!=='EEXIST'||n===1000)throw error;}}
    const active=await this.current();
    await fs.cp(path.join(active.directory,'Modelos'),path.join(directory,'Modelos'),{recursive:true,errorOnExist:true,force:false});
    await fs.mkdir(path.join(directory,'Aulas'));await fs.mkdir(path.join(directory,'.archey'));
    await fs.writeFile(path.join(directory,'.archey/catalog.json'),JSON.stringify({version:1,subjects:[]},null,2),{flag:'wx'});
    const semester={id:randomUUID(),name,directory};config.semesters.push(semester);config.activeSemesterId=semester.id;await this.write(config);return semester.id;
  });}
  async relocate(basePath) {
    if(typeof basePath!=='string'||!path.isAbsolute(basePath))throw new Error('Escolha uma pasta absoluta.');
    const portable=path.join(this.root,'tools/python/python.exe');
    const python=await fs.access(portable).then(()=>portable,()=>path.join(this.root,'tools/qa/Scripts/python.exe'));
    try {const result=await execute(python,['-X','utf8',path.join(__dirname,'storage-migrate.py'),'--root',this.root,'--base',basePath],{windowsHide:true,shell:false,encoding:'utf8',maxBuffer:1024*1024,timeout:600000});return JSON.parse(result.stdout);}
    catch(error){throw new Error(error.stderr?.trim().split(/\r?\n/).at(-1)||'Não foi possível transferir a biblioteca. O local anterior foi preservado.');}
  }
}
module.exports={Storage};
