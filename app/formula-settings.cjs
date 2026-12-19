'use strict';
const fs=require('node:fs/promises');
const path=require('node:path');
const {DEFAULT_MODEL}=require('./formula-api.cjs');
class FormulaSettings {
  constructor(profile,safeStorage){this.file=path.join(profile,'formula-api.json');this.safe=safeStorage;}
  async read(){try{return JSON.parse(await fs.readFile(this.file,'utf8'));}catch(error){if(error.code==='ENOENT')return {version:1,model:DEFAULT_MODEL};throw Error('Configuração da API inválida.');}}
  async status(){const data=await this.read();return {model:data.model||DEFAULT_MODEL,connection:data.connection||'chatgpt',loginModel:data.loginModel||'',configured:!!data.key,storageAvailable:await this.safe.isAsyncEncryptionAvailable()};}
  async credentials(){const data=await this.read();if(!data.key)throw Error('Configure a chave em IA · Fórmulas no menu do Archey Notes.');try{const decoded=await this.safe.decryptStringAsync(Buffer.from(data.key,'base64'));return {apiKey:decoded.result,model:data.model||DEFAULT_MODEL};}catch{throw Error('Não foi possível desbloquear a chave da API. Configure-a novamente.');}}
  async save(input){
    if(!input||typeof input.model!=='string'||!/^[-a-zA-Z0-9._:]{1,100}$/.test(input.model))throw Error('Informe um nome de modelo válido.');
    const data=await this.read();data.version=1;data.model=input.model;
    if(input.connection!==undefined){if(!['chatgpt','api'].includes(input.connection))throw Error('Conexão inválida.');data.connection=input.connection;}
    if(input.loginModel!==undefined){if(typeof input.loginModel!=='string'||input.loginModel.length>150||/[\x00-\x1f]/.test(input.loginModel))throw Error('Modelo de login inválido.');data.loginModel=input.loginModel;}
    if(input.removeKey===true)delete data.key;
    else if(input.apiKey){
      if(typeof input.apiKey!=='string'||input.apiKey.length>512||/\s/.test(input.apiKey))throw Error('Chave inválida.');
      if(!await this.safe.isAsyncEncryptionAvailable())throw Error('Proteção de credenciais indisponível neste computador.');
      data.key=(await this.safe.encryptStringAsync(input.apiKey)).toString('base64');
    }
    await fs.mkdir(path.dirname(this.file),{recursive:true});const temporary=this.file+'.tmp';await fs.writeFile(temporary,JSON.stringify(data),{mode:0o600});await fs.rename(temporary,this.file);
    return this.status();
  }
}
module.exports={FormulaSettings};
