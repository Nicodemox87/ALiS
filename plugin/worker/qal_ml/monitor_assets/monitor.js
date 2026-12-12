'use strict';
const token=location.hash.slice(1),actions=['stop','resume','preview','project'];
const $=id=>document.getElementById(id),nf=new Intl.NumberFormat('it-IT');
let busy=false,polling=false,lastStatus=null,selectedParent=null,selectedLeaf=null;
const phases={completed:'Feature completate',failed:'Elaborazione ferma',canceled:'Arrestato',index:'Indicizzazione',prepare:'Preparazione del blocco','block feature progress':'Calcolo delle feature',verifying_file_bytes:'Verifica di integrità',validating_inputs:'Verifica iniziale',waiting_for_cloudcompare_exit:'Attesa chiusura CC',waiting_for_authorization:'Attesa autorizzazione',not_started:'Non avviato',starting:'Avvio da confermare',ready:'Feature calcolate',export:'Esportazione LAS',verifying_final_output:'Verifica del risultato',creating_display_preview:'Creazione anteprima',stop_requested:'Arresto richiesto'};
const states={completed:'Salvato',processing:'In elaborazione',partial:'Parziale',pending:'In attesa',failed:'Errore',empty:'Vuoto'};
const number=value=>Number.isFinite(value)?nf.format(value):'—';
const bytes=value=>{if(!Number.isFinite(value))return '—';const units=['B','KiB','MiB','GiB','TiB'];let unit=0;while(value>=1024&&unit<units.length-1){value/=1024;unit++}return new Intl.NumberFormat('it-IT',{maximumFractionDigits:unit<2?0:1}).format(value)+' '+units[unit]};
const percent=value=>Number.isFinite(value)?new Intl.NumberFormat('it-IT',{maximumFractionDigits:1}).format(Math.max(0,Math.min(100,value)))+'%':'—';
function text(id,value){$(id).textContent=value??'—'}
function disableActions(){actions.forEach(id=>$(id).disabled=true)}
function meter(id,value){$(id).hidden=!Number.isFinite(value);if(Number.isFinite(value))$(id).value=Math.max(0,Math.min(100,value))}
function timeLabel(value){if(!value)return '—';const date=new Date(value.replace(' ','T').replace(' +','+'));return Number.isNaN(date.getTime())?value:new Intl.DateTimeFormat('it-IT',{day:'2-digit',month:'short',hour:'2-digit',minute:'2-digit',second:'2-digit'}).format(date)}
async function request(path,options){const response=await fetch(path,{...options,signal:AbortSignal.timeout(10000)});const result=await response.json();if(!response.ok)throw Error(result.message||result.error||response.status);return result}
function command(message){text('command',message);$('command').hidden=!message}
async function action(name){
  if(busy||!lastStatus?.actions?.[name])return;
  if(name==='project'&&!confirm('Riaprire il progetto completo in CloudCompare? Può richiedere molta RAM e non carica automaticamente tutti i nuovi scalari.'))return;
  busy=true;disableActions();
  try{const result=await request('/'+name,{method:'POST',headers:{'X-ALiS-Token':token}});command(result.message)}catch(error){command('Comando non eseguito: '+error.message)}finally{busy=false;await update()}
}
function svg(tag,attributes={},content){const node=document.createElementNS('http://www.w3.org/2000/svg',tag);Object.entries(attributes).forEach(([key,value])=>node.setAttribute(key,String(value)));if(content!==undefined)node.textContent=content;return node}
function renderMap(data){
  const map=$('blockMap');map.replaceChildren();let selected=data.parents.find(x=>x.key===selectedParent);
  if(selectedParent&&!selected){selectedParent=null;selectedLeaf=null}
  const items=selected?data.leaves.filter(x=>x.parent===selectedParent):data.parents;
  $('resetMap').disabled=!selected;$('mapEmpty').hidden=items.length>0;
  text('mapHint',selected?'Blocco '+selected.key+' · sottoblocchi effettivi. Le aree non ancora suddivise restano non pianificate.':'Seleziona un blocco per esplorare i sottoblocchi effettivi. Nord in alto.');
  const extents=selected?[selected]:data.parents;
  if(!extents.length){text('selectedName','Intera nuvola');text('selectedDetails','La griglia non è ancora disponibile. Nessun blocco viene inventato.');return}
  const x0=Math.min(...extents.map(x=>x.bounds[0])),y0=Math.min(...extents.map(x=>x.bounds[1])),x1=Math.max(...extents.map(x=>x.bounds[2])),y1=Math.max(...extents.map(x=>x.bounds[3]));
  const scale=Math.min(900/Math.max(1e-9,x1-x0),560/Math.max(1e-9,y1-y0)),ox=(1000-(x1-x0)*scale)/2,oy=(680-(y1-y0)*scale)/2;
  const box=b=>({x:ox+(b[0]-x0)*scale,y:oy+(y1-b[3])*scale,width:(b[2]-b[0])*scale,height:(b[3]-b[1])*scale});
  if(selected)map.append(svg('rect',{...box(selected.bounds),fill:'#edf2f4',stroke:'#c8d8df','stroke-dasharray':'6 5','stroke-width':2}));
  map.append(svg('text',{x:946,y:36,'text-anchor':'middle',class:'map-axis'},'N'));map.append(svg('path',{d:'M946 73 V46 M939 55 L946 46 L953 55',stroke:'#69818f',fill:'none','stroke-width':2}));
  items.forEach(item=>{
    const b=box(item.bounds),group=svg('g',{class:'block '+item.status+(selectedLeaf===item.key?' selected':''),tabindex:0,role:'button','aria-label':item.key+': '+states[item.status]});
    group.append(svg('title',{},item.key+' · '+states[item.status]+' · '+(item.points===null?'Conteggio non ancora disponibile':number(item.points)+' punti')));
    group.append(svg('rect',{...b,rx:Math.min(5,b.width/12)}));
    if(b.width>=34&&b.height>=24){const label=selected?item.key.slice(selectedParent.length)||item.key:item.key;group.append(svg('text',{x:b.x+b.width/2,y:b.y+b.height/2,'text-anchor':'middle','dominant-baseline':'middle','font-size':Math.min(18,b.width/(label.length*.65+1))},label))}
    const choose=()=>{if(!selected){selectedParent=item.key;selectedLeaf=null}else selectedLeaf=item.key;renderMap(data)};
    group.addEventListener('click',choose);group.addEventListener('keydown',event=>{if(event.key==='Enter'||event.key===' '){event.preventDefault();choose()}});map.append(group);
  });
  if(selected){const leaf=data.leaves.find(x=>x.key===selectedLeaf);text('selectedName',leaf?leaf.key:selected.key);text('selectedDetails',leaf?states[leaf.status]+' · '+(leaf.points===null?'punti da confermare':number(leaf.points)+' punti'):states[selected.status]+' · '+number(selected.saved_points)+' / '+number(selected.points)+' punti salvati · '+number(selected.saved_leaves)+' sottoblocchi salvati')}else{text('selectedName','Intera nuvola');text('selectedDetails',number(data.completed_parents)+' blocchi principali completati · '+number(data.completed_leaves)+' sottoblocchi salvati')}
  text('blockNote',data.note);
}
function renderResources(resources,device){
  const r=resources||{},system=r.system||{},job=r.job||{},gpu=r.gpu||{};
  text('cpuValue',percent(system.cpu_percent));meter('cpuMeter',system.cpu_percent);text('jobCpu','CPU del job: '+percent(job.cpu_percent_pc)+' della capacità del PC');
  const total=system.ram_total_bytes,free=system.ram_available_bytes,used=Number.isFinite(total)&&Number.isFinite(free)?total-free:null;
  text('ramValue',used===null?'—':bytes(used)+' / '+bytes(total));meter('ramMeter',used===null?null:100*used/total);
  text('jobRam','RAM residente del job: '+bytes(job.rss_bytes));text('jobPrivate','Memoria impegnata del job: '+bytes(job.private_bytes)+' · non coincide con la RAM residente');
  const card=gpu.available?gpu.devices?.[0]:null;text('gpuValue',card?percent(card.utilization_percent):'N/D');meter('gpuMeter',card?.utilization_percent);text('gpuName',card?card.name:gpu.reason||'GPU non rilevata');text('vramValue',card?'VRAM PC: '+bytes(card.used_bytes)+' / '+bytes(card.total_bytes):'Nessun dato GPU stimato');
  text('readRate',Number.isFinite(job.read_bytes_s)?bytes(job.read_bytes_s)+'/s':'Campionamento…');text('writeRate',Number.isFinite(job.write_bytes_s)?bytes(job.write_bytes_s)+'/s':'Campionamento…');
  text('diskName',r.disk?'Disco '+r.disk.path:'Disco di lavoro');text('diskFree',r.disk?bytes(r.disk.free_bytes)+' liberi':'—');text('resourceTime',timeLabel(r.sampled_at));
  text('resourceNote','Valori attuali, non picchi storici. GPU dell’intero PC: include altri programmi e visualizzazione. CPU e I/O del job includono monitor backend e worker effettivi.');
  text('device',device?.selected==='cuda'?'Motore CUDA':device?.selected==='cpu'?'Motore CPU':'Motore da verificare');text('deviceReason',device?.reason||'La selezione del motore non è ancora registrata.');
}
function render(status){
  lastStatus=status;$('connection').hidden=true;text('connectionBadge','Collegato · locale');$('connectionBadge').classList.remove('offline');
  text('sourcePoints',number(status.source_points));text('cloudName',status.job_label?.split(' — ')[0]||'Nuvola');text('stage',phases[status.stage]||status.stage_label||status.stage);
  text('updated','Ultimo evento · '+timeLabel(status.updated_at));text('activity',status.active?'Elaborazione attiva':status.stage==='completed'?'Lavoro completato':'Nessun calcolo attivo');$('activityDot').className='dot '+(status.active?'running':status.stage==='completed'?'complete':'');
  const blocks=status.blocks||{parents:[],leaves:[],completed_points:0,completed_leaves:0,completed_parents:0};
  text('savedPoints',number(blocks.completed_points));text('savedFraction',percent(status.source_points?100*blocks.completed_points/status.source_points:null)+' della sorgente · checkpoint salvati');text('parentCount',number(blocks.completed_parents)+' / '+number(blocks.parents.length));text('leafCount',number(blocks.completed_leaves)+' sottoblocchi salvati');renderMap(blocks);
  const done=Number(status.done),total=Number(status.total),ratio=total>0?Math.max(0,Math.min(100,100*done/total)):null;
  text('phaseTitle',phases[status.stage]||status.stage_label||'Avanzamento della fase');text('phasePercent',percent(ratio));
  if(ratio===null)$('bar').removeAttribute('value');else $('bar').value=ratio;
  text('count',total>0?number(Math.min(Math.max(0,done),total))+' / '+number(total)+' · fase corrente, non intero workflow':'Nessuna percentuale disponibile per questa fase');
  text('message',(status.message||'')+(done>total&&total>0?' · Il valore del worker supera il limite; la visualizzazione è limitata al 100%. Il salvataggio è confermato dai checkpoint.':''));
  text('nativePid',status.native_pid?String(status.native_pid):'Non attivo');text('attempt',number(status.attempt));renderResources(status.resources,status.device);
  actions.forEach(id=>$(id).disabled=busy||!status.actions?.[id]);text('error',status.error?[status.error,status.traceback,status.error_file].filter(Boolean).join('\n\n'):'Nessun errore registrato');if(status.error)$('diagnostics').open=true;
  const features=$('features');features.replaceChildren();(status.feature_keys||[]).forEach(key=>{const chip=document.createElement('span');chip.textContent=key;features.append(chip)});text('jobRoot',status.job_root);text('paths',Object.keys(status.outputs||{}).length?JSON.stringify(status.outputs,null,2):'I percorsi dei risultati compariranno dopo la produzione.');
}
function disconnected(error){disableActions();text('connection','MONITOR DISCONNESSO — attività non verificabile. Nessun comando inviato. '+error.message);$('connection').hidden=false;text('connectionBadge','Connessione persa');$('connectionBadge').classList.add('offline');text('activity','Stato da verificare');$('activityDot').className='dot';document.querySelectorAll('.block.processing').forEach(node=>{node.classList.remove('processing');node.classList.add('pending')})}
async function update(){if(polling)return;polling=true;try{render(await request('/status'))}catch(error){disconnected(error)}finally{polling=false}}
actions.forEach(name=>$(name).addEventListener('click',()=>action(name)));$('resetMap').addEventListener('click',()=>{selectedParent=selectedLeaf=null;if(lastStatus)renderMap(lastStatus.blocks)});
setInterval(update,2000);update();
