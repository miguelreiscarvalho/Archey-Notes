(() => {
  const home=document.querySelector('#workspace-home'), editor=document.querySelector('#workspace-editor'), surface=document.querySelector('#editor-surface');
  let view='home',ready=false,scheduled=false,reservedRight=null;
  async function updateLayout(){
    scheduled=false;
    const sidebar=document.querySelector('.sidebar').getBoundingClientRect();
    // An owned native GTK window draws above Electron. Reserve the complete
    // compact shelf before showing it, and only release its area after hiding.
    const compactRight=16+parseFloat(getComputedStyle(document.querySelector('.sidebar')).width);
    const editorLeft=document.documentElement.dataset.navReveal==='open'||reservedRight!==null?compactRight+16:0;
    const x=view==='editor'?editorLeft:Math.max(0,(reservedRight===null?sidebar.right:Math.max(sidebar.right,reservedRight))+16),y=view==='editor'?0:8,gap=view==='editor'?0:8,width=Math.max(1,innerWidth-x-gap),height=Math.max(1,innerHeight-y-gap);
    Object.assign(surface.style,{left:x+'px',top:y+'px',width:width+'px',height:height+'px'});
    await window.study.workspaceLayout({x,y,width,height,viewportWidth:innerWidth,viewportHeight:innerHeight,visible:view==='editor'});
  }
  function schedule(){if(!scheduled){scheduled=true;requestAnimationFrame(updateLayout);}}
  function show(next){
    view=next;editor.disabled=!ready;document.querySelector('#editor-loading').hidden=ready;
    document.documentElement.dataset.workspace=view;surface.hidden=view!=='editor';
    window.dispatchEvent(new CustomEvent('workspace:view',{detail:{view}}));
    editor.classList.toggle('active',view==='editor');
    if(view==='editor')editor.setAttribute('aria-current','page');else editor.removeAttribute('aria-current');
    document.querySelectorAll('[data-view]').forEach(button=>{
      const active=view==='home'&&button.dataset.view===currentView;
      button.classList.toggle('active',active);
      if(active)button.setAttribute('aria-current','page');else button.removeAttribute('aria-current');
    });
    schedule();
  }
  async function run(fn){try{const r=await fn();if(!r.ok)throw new Error(r.error);if(r.data){ready=true;editor.disabled=false;show('editor');}}catch(error){document.querySelector('#status').textContent=error.message;document.querySelector('#status').classList.add('error');show('home');}}
  home.addEventListener('click',()=>show('home'));editor.addEventListener('click',()=>{if(ready)show('editor');});
  document.querySelector('#workspace-open').addEventListener('click',()=>run(()=>window.study.workspaceOpen()));
  document.querySelector('#workspace-new').addEventListener('click',()=>run(()=>window.study.workspaceNew()));
  document.querySelectorAll('[data-view]').forEach(button=>button.addEventListener('click',()=>show('home')));
  window.study.onWorkspaceEvent(event=>{
    if(event.type==='home'){setView('library');show('home');}
    else if(event.type==='navigation'){if(view==='editor')window.editorNavigationUi.toggle();}
    else if(event.type==='show'){ready=true;editor.disabled=false;show('editor');}
    else if(event.type==='closed'){ready=false;editor.disabled=true;show('home');}
    else if(event.type==='error'){document.querySelector('#status').textContent=event.message;show('home');}
  });
  window.addEventListener('navigation:motion-start',()=>{const sidebar=document.querySelector('.sidebar');reservedRight=view==='editor'?16+parseFloat(getComputedStyle(sidebar).width):sidebar.getBoundingClientRect().left+264;schedule();});
  window.addEventListener('navigation:motion-end',()=>{reservedRight=null;schedule();});
  new ResizeObserver(schedule).observe(document.querySelector('.sidebar'));
  new MutationObserver(schedule).observe(document.documentElement,{attributes:true,attributeFilter:['data-nav','data-nav-reveal']});
  addEventListener('resize',schedule);addEventListener('workspace:sync',()=>{editor.disabled=!ready;});show('home');
  window.workspaceUi={show,updateLayout};
})();
