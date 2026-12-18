// Test the browser controller using a small DOM/transport adapter without launching Chromium.
const fs = require('fs'), vm = require('vm'), assert = require('assert');
const nodes = new Map();
function node(id) {
  if (!nodes.has(id)) nodes.set(id, {textContent:'',elements:{},replaceChildren(){},append(){},setAttribute(){},removeAttribute(){}});
  return nodes.get(id);
}
const form=node('preferences');for (const k of ['feed','hours','brightness','timezone','password']) form.elements[k]={};
const state={mode:'Idle',current:{available:true,title:'Forecast',bytes:123456,durationMs:730000},backup:{available:false},hours:3};
let offline=false,lastRequest;
const ctx={
  document:{getElementById:node,querySelector:node,querySelectorAll:()=>[],createElement:()=>({})},
  window:{addEventListener(){}},location:{hash:'#player'},setTimeout(){},AbortSignal,
  fetch:async (path,opts)=>{
    if(offline)throw Error('radio off');
    if(path==='/api/status')return {ok:true,json:async()=>state};
    lastRequest={path,opts};return {ok:true,status:202,text:async()=> 'Playback requested'};
  }
};
vm.createContext(ctx);
vm.runInContext(fs.readFileSync(require('path').join(__dirname,'../sd/www/app.js'),'utf8'),ctx);
(async()=>{
  await ctx.refresh();assert.equal(node('currentTitle').textContent,'Forecast');
  assert(node('currentMeta').textContent.includes('12:10'));
  assert.equal(node('[data-action="backup"]').disabled,true);
  vm.runInContext("deviceKey='test-access-key'",ctx);
  await ctx.send('/api/action',{action:'play'});
  assert.equal(lastRequest.opts.headers['X-Device-Key'],'test-access-key');
  assert.equal(JSON.parse(lastRequest.opts.body).action,'play');
  offline=true;await ctx.refresh();assert.equal(node('connection').textContent,'Waiting for player');
  offline=false;await ctx.refresh();assert.equal(node('message').textContent,'Connected to the player.');
  ctx.location.hash='#settings';ctx.navigate();assert.equal(node('settings').hidden,false);assert.equal(node('player').hidden,true);
  console.log('PASS web controller (mock transport): metadata, play POST, unavailable backup, disconnect, reconnect, navigation');
})().catch(e=>{console.error(e);process.exitCode=1;});
