(() => {
 const get=id=>document.getElementById(id),dialog=get('formula-settings-dialog'),form=get('formula-settings-form'),status=get('formula-settings-status'),model=get('formula-model'),key=get('formula-key'),connection=get('formula-connection'),loginModel=get('formula-login-model');
 const unwrap=result=>{if(!result.ok)throw Error(result.error);return result.data;};
 let preferences={},timer=null,pollBusy=false,connected=false;
 function mode(){const login=connection.value==='chatgpt';get('formula-chatgpt-fields').hidden=!login;get('formula-api-fields').hidden=login;model.disabled=login;key.disabled=login;get('formula-key-remove').hidden=login;}
 function describe(data){preferences=data;model.value=data.model;connection.value=data.connection||'chatgpt';key.value='';key.placeholder=data.configured?'Chave salva · deixe vazio para manter':'Cole sua chave aqui';get('formula-key-remove').disabled=!data.configured;mode();status.textContent=connection.value==='chatgpt'?'Entre com ChatGPT para converter usando sua assinatura.':data.configured?'Chave configurada.':'Nenhuma chave configurada.';}
 async function refresh(){
  status.textContent='Verificando conexão com ChatGPT…';
  try{const data=unwrap(await window.study.formulaLoginStatus());if(connection.value!=='chatgpt'||!dialog.open)return;connected=data.connected;const selected=loginModel.value||preferences.loginModel;
   loginModel.replaceChildren(...data.models.map(m=>{const option=document.createElement('option');option.value=m.id;option.textContent=m.name;return option;}));
   if([...loginModel.options].some(o=>o.value===selected))loginModel.value=selected;
   else if([...loginModel.options].some(o=>o.value==='gpt-6.2-sol'))loginModel.value='gpt-6.2-sol';
   get('formula-login').disabled=connected;
   status.textContent=connected?(data.models.length?'Conta conectada. Selecione o modelo e salve.':'Conta conectada, mas nenhum modelo com suporte a imagens está disponível.'):'Conta ainda não conectada.';
  }catch(error){connected=false;if(connection.value==='chatgpt'&&dialog.open)status.textContent=error.message;}
 }
 get('formula-settings-open').addEventListener('click',async()=>{
  try{describe(unwrap(await window.study.formulaSettings(true)));dialog.showModal();if(connection.value==='chatgpt')refresh();}catch(error){await window.study.formulaSettings(false);get('status').textContent=error.message;}
 });
 connection.addEventListener('change',()=>{mode();if(connection.value==='chatgpt')refresh();else status.textContent='A API usa créditos próprios da organização.';});
 get('formula-settings-cancel').addEventListener('click',()=>dialog.close());
 dialog.addEventListener('close',()=>{clearInterval(timer);timer=null;key.value='';get('formula-login-code').value='';window.study.formulaLoginCancel();window.study.formulaSettings(false);});
 get('formula-login-refresh').addEventListener('click',refresh);
 async function poll(){if(pollBusy)return;pollBusy=true;try{const data=unwrap(await window.study.formulaLoginPoll());if(data.status==='pending')return;clearInterval(timer);timer=null;get('formula-login-code-field').hidden=true;get('formula-login-instructions').textContent='';if(data.status==='complete')await refresh();else{get('formula-login').disabled=false;status.textContent=data.status==='expired'?'Login expirou. Tente novamente.':'Login não concluído. Tente novamente.';}}catch(error){clearInterval(timer);timer=null;get('formula-login').disabled=false;status.textContent=error.message;}finally{pollBusy=false;}}
 get('formula-login').addEventListener('click',async()=>{
  get('formula-login').disabled=true;status.textContent='Abrindo login no navegador…';
  try{const data=unwrap(await window.study.formulaLoginStart());get('formula-login-instructions').textContent=data.instructions;get('formula-login-code-field').hidden=data.mode!=='code';status.textContent='Conclua o login no navegador.';clearInterval(timer);timer=setInterval(poll,1500);}catch(error){get('formula-login').disabled=false;status.textContent=error.message;}
 });
 get('formula-login-complete').addEventListener('click',async()=>{try{unwrap(await window.study.formulaLoginComplete(get('formula-login-code').value));get('formula-login-code').value='';await poll();}catch(error){status.textContent=error.message;}});
 async function save(removeKey=false){
  if(connection.value==='chatgpt'&&(!connected||!loginModel.value)){status.textContent='Conecte sua conta e selecione um modelo com suporte a imagens.';return;}
  const saveButton=form.querySelector('button[type="submit"]');saveButton.disabled=true;
  try{const data=unwrap(await window.study.saveFormulaSettings({model:model.value.trim(),apiKey:connection.value==='api'?key.value.trim():'',removeKey,connection:connection.value,loginModel:loginModel.value}));preferences=data;key.value='';status.textContent=removeKey?'Chave removida.':'Configuração salva.';get('formula-key-remove').disabled=!data.configured;}catch(error){status.textContent=error.message;}finally{saveButton.disabled=false;}
 }
 form.addEventListener('submit',event=>{event.preventDefault();save();});get('formula-key-remove').addEventListener('click',()=>save(true));
})();
