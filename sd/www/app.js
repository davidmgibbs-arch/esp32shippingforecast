'use strict';
const el = id => document.getElementById(id);
let deviceKey = '', populated = false, waiting = false;
const pages = ['player','areas','settings','diagnostics'];
function navigate() {
  const id = pages.includes(location.hash.slice(1)) ? location.hash.slice(1) : 'player';
  pages.forEach(page => { el(page).hidden = page !== id; });
  document.querySelectorAll('nav a').forEach(a => {
    if (a.hash === '#'+id) a.setAttribute('aria-current','page'); else a.removeAttribute('aria-current');
  });
}
function date(value) { return value > 1609459200 ? new Date(value*1000).toLocaleString() : 'Unavailable'; }
function record(id, r) {
  el(id+'Title').textContent = r.available ? (r.title || 'Shipping Forecast') : 'No recording available';
  el(id+'Meta').textContent = r.available ? [r.date,r.durationMs ? Math.floor(r.durationMs/60000)+':'+String(Math.floor(r.durationMs/1000)%60).padStart(2,'0') : '',(r.bytes/1048576).toFixed(1)+' MiB'].filter(Boolean).join(' · ') : '';
  document.querySelector('[data-action="'+(id==='current'?'play':'backup')+'"]').disabled = !r.available;
}
async function refresh() {
  try {
    const res = await fetch('/api/status',{cache:'no-store',signal:AbortSignal.timeout(3500)});
    if (!res.ok) throw Error(res.status);
    const s = await res.json();
    el('connection').textContent = s.mode;
    record('current',s.current); record('backup',s.backup);
    el('checks').textContent = 'Last successful check · '+date(s.lastCheck)+' | Last download · '+date(s.lastUpdate);
    const stats = el('stats'); stats.replaceChildren();
    for (const [key,v] of Object.entries(s)) {
      if (typeof v === 'object' || ['feed','timezone','hours','brightness'].includes(key)) continue;
      const dt=document.createElement('dt'), dd=document.createElement('dd');
      dt.textContent=key.replace(/([A-Z])/g,' $1'); dd.textContent=['lastTimeSync','lastUpdate','lastCheck'].includes(key)?date(v):String(v);
      stats.append(dt,dd);
    }
    if (!populated) {
      for(const k of ['feed','hours','brightness','timezone']) el('preferences').elements[k].value=s[k];
      populated=true;
    }
    if(waiting){el('message').textContent='Connected to the player.';waiting=false;}
  } catch { el('connection').textContent='Waiting for player'; waiting=true; }
  finally { setTimeout(refresh,4000); }
}
async function unlock(){
  if(deviceKey)return true;
  const dialog=el('login');el('key').value='';dialog.showModal();
  await new Promise(resolve=>dialog.addEventListener('close',resolve,{once:true}));
  if(dialog.returnValue!=='ok')return false;
  deviceKey=el('key').value.trim();el('key').value='';return !!deviceKey;
}
async function send(path,body){
  if(!await unlock())return;
  try{
    const res=await fetch(path,{method:'POST',headers:{'Content-Type':'application/json','X-Device-Key':deviceKey},body:JSON.stringify(body)});
    if(res.status===403)deviceKey='';
    const message=await res.text();el('message').textContent=message;
    if(res.ok&&path==='/api/settings'){populated=false;el('preferences').elements.password.value='';}
  }catch{el('message').textContent='Connection interrupted. Waiting for the player.';}
}
document.querySelectorAll('[data-action]').forEach(b=>b.onclick=()=>{
  const action=b.dataset.action;
  if(['clear','restart','setup'].includes(action)&&!confirm(b.textContent+'?'))return;
  send('/api/action',{action});
});
el('preferences').onsubmit=e=>{
  e.preventDefault();
  const values=Object.fromEntries(new FormData(e.target));values.hours=Number(values.hours);values.brightness=Number(values.brightness);
  if(!values.ssid){delete values.ssid;delete values.password;}
  send('/api/settings',values);
};
document.querySelectorAll('[data-log]').forEach(b=>b.onclick=async()=>{
  if(!await unlock())return;
  try{
    const r=await fetch('/api/'+b.dataset.log,{headers:{'X-Device-Key':deviceKey}});
    if(!r.ok){if(r.status===403)deviceKey='';throw Error(await r.text());}
    const url=URL.createObjectURL(await r.blob()),a=document.createElement('a');
    a.href=url;a.download=b.dataset.log+'.txt';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
  }catch(e){el('message').textContent=e.message;}
});
window.addEventListener('hashchange',navigate);navigate();refresh();
