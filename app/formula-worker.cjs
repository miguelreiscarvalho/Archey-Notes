'use strict';
const {parentPort,workerData}=require('node:worker_threads');
const fs=require('node:fs/promises');
const path=require('node:path');
const {spawn}=require('node:child_process');
const {transcribe,imageSize}=require('./formula-api.cjs');
const {transcribeChatGpt}=require('./formula-chatgpt.cjs');
async function render(latex,folder,root){
  const target=path.join(folder,'render-0');await fs.mkdir(target);
  const source='\\documentclass[border=0pt]{standalone}\n\\usepackage{amsmath,amssymb}\n\\begin{document}$\\displaystyle '+latex+'$\\end{document}';
  await fs.writeFile(path.join(target,'formula.tex'),source,'utf8');
  const executable=path.join(root,'tools/TinyTeX/bin/windows/pdflatex.exe');
  await new Promise((resolve,reject)=>{
    const child=spawn(executable,['-no-shell-escape','-halt-on-error','-interaction=nonstopmode','formula.tex'],{cwd:target,windowsHide:true,stdio:'ignore',shell:false});
    const timer=setTimeout(()=>{child.kill();reject(Error('Tempo limite ao renderizar a fórmula.'));},15000);
    const cancel=setInterval(async()=>{if(await fs.access(path.join(folder,'cancel')).then(()=>true,()=>false))child.kill();},120);
    child.once('error',()=>{clearTimeout(timer);clearInterval(cancel);reject(Error('TinyTeX indisponível para renderizar a fórmula.'));});
    child.once('exit',code=>{clearTimeout(timer);clearInterval(cancel);code===0?resolve():reject(Error('Não foi possível renderizar a fórmula. Manuscrito preservado.'));});
  });
  const pdf=await fs.readFile(path.join(target,'formula.pdf'));if(pdf.length>4000000||!pdf.subarray(0,5).equals(Buffer.from('%PDF-')))throw Error('PDF da fórmula inválido.');
}
async function run({folder,root,credentials}){
  const image=await fs.readFile(path.join(folder,'ink.png'));const {width,height}=imageSize(image);
  const controller=new AbortController();const timer=setTimeout(()=>controller.abort(),60000);
  const cancel=setInterval(async()=>{if(await fs.access(path.join(folder,'cancel')).then(()=>true,()=>false))controller.abort();},100);
  let result;try{result=await (credentials.transport==='chatgpt'?transcribeChatGpt:transcribe)(image,{...credentials,signal:controller.signal});}finally{clearTimeout(timer);clearInterval(cancel);}
  if(result.status!=='formula')return {status:result.status==='ambiguous'?'ambiguous':'no-formula',count:0};
  if(await fs.access(path.join(folder,'cancel')).then(()=>true,()=>false))throw Error('Conversão cancelada.');
  await render(result.latex,folder,root);
  return {status:'ok',count:1,width,height,latex:result.latex,pdf:'render-0/formula.pdf'};
}
if(parentPort)run(workerData).then(result=>parentPort.postMessage(result)).catch(error=>parentPort.postMessage({status:'error',message:error.message,apiError:error.apiError}));
module.exports={run,render};
