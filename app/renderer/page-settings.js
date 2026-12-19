(() => {
  const $=id=>document.getElementById(id),pt=72/2.54;
  const presets={a4:[21,29.7],a5:[14.8,21],a3:[29.7,42],letter:[21.59,27.94],legal:[21.59,35.56]};
  let modelId=null,catalog={styles:[],models:[]},timer,revision=0,pdf=false,refreshing=false;
  const unwrap=response=>{if(!response.ok)throw Error(response.error);return response.data;};
  function value(){return {width:Number($('page-width').value)*pt,height:Number($('page-height').value)*pt,color:$('page-color').value,styleId:$('page-style').value,modelId};}
  function selected(){
    for(const button of $('page-models').querySelectorAll('button'))button.setAttribute('aria-pressed',String((button.dataset.model||null)===modelId));
    $('page-color').disabled=!!modelId||pdf;
    $('page-style').disabled=!!modelId||pdf;
  }
  function render(){
    clearTimeout(timer);const current=++revision;
    $('page-preview').hidden=true;
    if(pdf){$('page-preview-status').textContent='O PDF define o formato e o fundo das páginas.';$('page-preview-size').textContent='';return;}
    $('page-preview-status').textContent='Atualizando prévia…';
    timer=setTimeout(async()=>{
      try{
        const spec=value();const image=unwrap(await window.study.pagePreview(spec));if(current!==revision)return;
        $('page-preview').src=image;$('page-preview').hidden=false;$('page-preview-status').textContent='';
        $('page-preview-size').textContent=`${(spec.width/pt).toFixed(2)} × ${(spec.height/pt).toFixed(2)} cm`;
      }catch(error){if(current===revision){$('page-preview').hidden=true;$('page-preview-status').textContent=error.message;}}
    },180);
  }
  function tile(name,id,thumbnail){
    const button=document.createElement('button');button.type='button';button.className='page-model-tile';button.dataset.model=id||'';
    if(thumbnail){const img=document.createElement('img');img.src=thumbnail;img.alt='';button.append(img);}
    const text=document.createElement('span');text.textContent=name;button.append(text);
    button.addEventListener('click',()=>{modelId=id;selected();render();});return button;
  }
  async function refresh(){
    if(refreshing)return;refreshing=true;
    try{
      const previous=$('page-style').value;catalog=unwrap(await window.study.pageCatalog());
      $('page-style').replaceChildren(...catalog.styles.map(style=>{const option=document.createElement('option');option.value=style.id;option.textContent=style.name;return option;}));
      if(catalog.styles.some(style=>style.id===previous))$('page-style').value=previous;
      if(modelId&&!catalog.models.some(model=>model.id===modelId))modelId=null;
      $('page-models').replaceChildren(tile('Pauta do Xournal',null),...catalog.models.map(model=>tile(model.name,model.id,model.thumbnail)));
      $('page-model-status').textContent=catalog.models.length?'Mesma galeria das configurações de página do editor.':'Nenhum modelo importado. Importe uma imagem em Configurações de Página → Usuário, no editor.';
      selected();render();
    }catch(error){$('page-model-status').textContent=error.message;}finally{refreshing=false;}
  }
  for(const id of ['page-width','page-height'])$(id).addEventListener('input',()=>{$('page-preset').value='custom';$('page-orientation').value=Number($('page-width').value)>Number($('page-height').value)?'landscape':'portrait';render();});
  $('page-preset').addEventListener('change',()=>{const size=presets[$('page-preset').value];if(!size)return;const [w,h]=$('page-orientation').value==='landscape'?[size[1],size[0]]:size;$('page-width').value=w;$('page-height').value=h;render();});
  $('page-orientation').addEventListener('change',()=>{const w=Number($('page-width').value),h=Number($('page-height').value),landscape=$('page-orientation').value==='landscape';$('page-width').value=landscape?Math.max(w,h):Math.min(w,h);$('page-height').value=landscape?Math.min(w,h):Math.max(w,h);render();});
  for(const id of ['page-color','page-style'])$(id).addEventListener('input',render);
  $('page-model-refresh').addEventListener('click',refresh);
  window.pageSettingsUi={value,refresh,pdf(active){if(pdf===active)return;pdf=active;document.querySelectorAll('.page-options input,.page-options select,.page-options button').forEach(control=>control.disabled=active);selected();render();}};
  window.pageSettingsUi.ready=refresh();
})();
