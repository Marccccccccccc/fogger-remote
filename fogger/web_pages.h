// Web page parts for the fogger. Kept out of fogger.ino because the Arduino
// IDE can mistake the JavaScript in here for sketch code.
#pragma once

const char PAGE_HEAD[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="theme-color" content="#10151b"><title>Fogger</title><style>
:root{--bg:#10151b;--panel:#19212a;--line:#303c49;--text:#edf2f6;--dim:#a3b1be;--lamp:#8fa3b5;--ok:#5bd08a;--bad:#ff8a75;color-scheme:dark}
html{scroll-behavior:smooth}@media(prefers-reduced-motion:reduce){html{scroll-behavior:auto}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font:16px/1.45 system-ui,sans-serif;-webkit-tap-highlight-color:transparent}
main{max-width:860px;margin:0 auto;padding:16px 16px 40px}
header{display:flex;align-items:center;justify-content:space-between;margin-bottom:12px}
h1{font-size:22px;margin:0}h2{font-size:17px;margin:0 0 12px}
a{color:var(--text)}header a{display:inline-flex;align-items:center;min-height:44px}
p{margin:0 0 12px}.dim{color:var(--dim)}
.status{display:flex;flex-wrap:wrap;gap:0 20px;color:var(--dim);font-size:14px;margin:-8px 0 6px}
.status a{display:inline-flex;align-items:center;min-height:44px;color:inherit;text-decoration:none}.status a:hover{color:var(--text)}
.gear{justify-content:center;width:44px;margin-right:-10px}.gear svg{width:26px;height:26px;fill:none;stroke:currentColor;stroke-width:1.8;stroke-linejoin:round}
section:target{outline:2px solid var(--text);scroll-margin-top:16px}
.status a::before{content:"";display:inline-block;width:8px;height:8px;border-radius:50%;background:var(--dim);margin-right:8px}
.status .ok::before{background:var(--ok)}.status .bad::before{background:var(--bad)}
.cols{display:grid;gap:16px}
@media(min-width:740px){.cols{grid-template-columns:1fr 1fr}}
section{background:var(--panel);border-radius:16px;padding:20px 16px}
button,.seg span{font:inherit;color:var(--text);background:#26313d;border:1px solid var(--line);border-radius:10px;min-height:46px;padding:8px 12px;cursor:pointer}
button:active{filter:brightness(1.25)}button:disabled{opacity:.45;cursor:default}
:focus-visible{outline:3px solid #fff;outline-offset:2px}
.fog{display:block;position:relative;width:196px;height:196px;margin:4px auto 20px;padding:0;border:0;border-radius:50%;
background:radial-gradient(circle at 50% 35%,#33414f,#202a34);box-shadow:0 0 46px -10px var(--lamp);transition:box-shadow .4s}
.fog:disabled{opacity:1}
.fog b{display:block;font-size:32px;line-height:1.2}.fog small{color:var(--dim);font-size:15px;font-variant-numeric:tabular-nums}
.fog svg{position:absolute;inset:0;transform:rotate(-90deg)}
.fog circle{fill:none;stroke-width:5;stroke:var(--line)}.fog .run{stroke:#fff;stroke-dasharray:100 200;stroke-dashoffset:101}
.seg{display:grid;grid-template-columns:repeat(5,1fr);gap:6px;border:0;padding:0;margin:0 0 12px}
.seg label{position:relative}.seg input{position:absolute;opacity:0;inset:0}
.seg span{display:grid;place-items:center;padding:0}
.seg input:checked+span{background:var(--text);color:var(--bg);font-weight:600}
.seg input:focus-visible+span{outline:3px solid #fff;outline-offset:2px}
.wide{width:100%}
.swatches{display:grid;grid-template-columns:repeat(7,1fr);gap:8px;margin-bottom:20px}
.swatches button{min-height:0;padding:0;aspect-ratio:1;border-radius:50%;border:0;background:var(--c)}
.swatches [aria-pressed=true]{box-shadow:0 0 0 3px var(--panel),0 0 0 6px #fff}
.row{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin-bottom:20px}
.row:last-child{margin-bottom:0}.row [aria-pressed=true]{background:var(--text);color:var(--bg);font-weight:600}
[data-effect]{position:relative;overflow:hidden;padding-bottom:13px}
[data-effect]::after{content:"";position:absolute;inset:auto 0 0;height:5px;background:var(--g)}
.seg.three{grid-template-columns:repeat(3,1fr);margin:0}
dl{display:grid;grid-template-columns:auto 1fr;gap:9px 16px;margin:0;font-size:15px}
dt{color:var(--dim)}dd{margin:0;text-align:right;overflow-wrap:anywhere;font-variant-numeric:tabular-nums}
#msg{min-height:24px;margin:12px 0 0;color:var(--bad)}
label.f{display:block;margin-bottom:16px;color:var(--dim);font-size:14px}
label.f input,label.f textarea{display:block;width:100%;margin-top:6px;padding:11px 12px;font:16px system-ui,sans-serif;color:var(--text);background:var(--bg);border:1px solid #5a6a7a;border-radius:10px}
.check{display:flex;align-items:center;gap:10px;min-height:44px;margin-bottom:12px}.check input{width:22px;height:22px;accent-color:var(--ok)}
label.f textarea{font:13px/1.4 ui-monospace,monospace;resize:vertical}
.go{width:100%;background:var(--text);color:var(--bg);font-weight:600}
</style></head><body><main>
)HTML";

const char HOME_TOP[] PROGMEM = R"HTML(<a class="gear" href="/wifi" aria-label="Settings" title="Settings"><svg viewBox="0 0 24 24" aria-hidden="true"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-2.8 1.17V21a2 2 0 1 1-4 0v-.09a1.65 1.65 0 0 0-2.9-1.09l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0-1.17-2.8H3a2 2 0 1 1 0-4h.09a1.65 1.65 0 0 0 1.09-2.9l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 2.8-1.17V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 2.9 1.09l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0 1.17 2.8H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/></svg></a></header>
<div class="status"><a id="wifi" href="#details">Checking</a><a id="mqtt" href="#details">MQTT</a></div>
<div class="cols"><section><h2>Fog</h2>
<button class="fog" id="fog"><svg viewBox="0 0 100 100" aria-hidden="true"><circle cx="50" cy="50" r="47"/><circle class="run" id="ring" cx="50" cy="50" r="47" pathLength="100"/></svg>
<b id="fogText">Fog</b><small id="fogTime">2 seconds</small></button>
<fieldset class="seg" id="times" aria-label="Fog length">
<label><input type="radio" name="t" value="500"><span>0.5 s</span></label>
<label><input type="radio" name="t" value="1000"><span>1 s</span></label>
<label><input type="radio" name="t" value="2000" checked><span>2 s</span></label>
<label><input type="radio" name="t" value="3000"><span>3 s</span></label>
<label><input type="radio" name="t" value="5000"><span>5 s</span></label></fieldset>
<button class="wide" id="off">Send fog off</button></section>
<section><h2>Lights<span class="dim" id="lightName"></span></h2>
)HTML";

const char HOME_EFFECTS[] PROGMEM = R"HTML(</section>
<section><h2>Effects</h2><div class="row">
)HTML";

const char HOME_END[] PROGMEM = R"HTML(</div><h2>Speed</h2><fieldset class="seg three" id="speeds" aria-label="Effect speed">
<label><input type="radio" name="s" value="1"><span>Slow</span></label>
<label><input type="radio" name="s" value="2" checked><span>Normal</span></label>
<label><input type="radio" name="s" value="3"><span>Fast</span></label></fieldset></section>
<section id="details"><h2>Details</h2><dl id="info"></dl></section></div><p id="msg" role="status"></p>
<script>
const $=id=>document.getElementById(id),lights=[...document.querySelectorAll('[data-code]')],effects=[...document.querySelectorAll('[data-effect]')];
document.title=document.querySelector('h1').textContent;
let busy=false;
async function send(url){
  try{const r=await fetch(url,{method:'POST'});if(!r.ok)throw 0;$('msg').textContent='';return true}
  catch(e){$('msg').textContent="The fogger didn't answer. Check that you're on the same Wi-Fi.";return false}
}
function showLight(code,effect=-1){
  let name='',lamp='';
  for(const b of lights){
    if(b.dataset.step)continue;
    const on=+b.dataset.code===code;b.setAttribute('aria-pressed',on&&effect<0);
    if(on){name=': '+b.dataset.name;lamp=b.style.getPropertyValue('--c')}
  }
  for(const b of effects){
    const on=+b.dataset.effect===effect;b.setAttribute('aria-pressed',on);
    if(on)name=': '+b.dataset.name;
  }
  $('lightName').textContent=name;
  document.body.style.setProperty('--lamp',lamp||'#8fa3b5');
}
for(const b of lights)b.onclick=async()=>{
  if(await send('/light?code='+b.dataset.code)&&!b.dataset.step)showLight(+b.dataset.code);
};
for(const b of effects)b.onclick=async()=>{
  if(await send('/effect?n='+b.dataset.effect))showLight(0,+b.dataset.effect);
};
$('speeds').onchange=e=>send('/speed?v='+e.target.value);
const chosen=()=>+document.querySelector('[name=t]:checked').value;
const words=ms=>ms/1000+(ms===1000?' second':' seconds');
$('times').onchange=()=>{if(!busy)$('fogTime').textContent=words(chosen())};
$('off').onclick=()=>send('/fogoff');
$('fog').onclick=async()=>{
  if(busy)return;
  const ms=chosen();setBusy(true);
  if(!await send('/fog?ms='+ms)){setBusy(false);return}
  $('ring').animate([{strokeDashoffset:0},{strokeDashoffset:101}],ms);
  const end=Date.now()+ms;
  $('fogText').textContent='Fogging';
  const tick=setInterval(()=>{
    const left=end-Date.now();
    if(left>0)$('fogTime').textContent=(left/1000).toFixed(1)+' s left';
    else{$('fogText').textContent='Stopping';$('fogTime').textContent='one moment'}
    // The fogger spends about 2 more seconds repeating the off signal
    if(left<-2000){clearInterval(tick);setBusy(false);refresh()}
  },100);
};
function setBusy(b){
  busy=b;for(const x of document.querySelectorAll('button'))x.disabled=b;
  if(!b){$('fogText').textContent='Fog';$('fogTime').textContent=words(chosen())}
}
function span(s){
  const d=Math.floor(s/86400),h=Math.floor(s/3600)%24,m=Math.floor(s/60)%60;
  return d?d+' d '+h+' h':h?h+' h '+m+' min':m?m+' min':Math.floor(s)+' s';
}
function showInfo(s){
  const signal=s.rssi>-60?'strong':s.rssi>-70?'good':s.rssi>-80?'weak':'very weak',online=s.wifi==='online';
  const rows=[['Web address',s.host],['IP address',s.ip],['Wi-Fi signal',online?s.rssi+' dBm, '+signal:'none'],['Wi-Fi channel',s.channel],
    ['Wi-Fi reconnects',Math.max(0,s.wifiJoins-1)],['Last Wi-Fi drop',s.lastDrop?span(s.uptime-s.lastDrop)+' ago':'none'],
    ['Running for',span(s.uptime)],['Fog bursts',s.fogCount],['Total fog time',(s.fogMs/1000).toFixed(1)+' s']];
  rows.push(['MQTT',s.mqtt]);
  if(s.broker)rows.push(['MQTT broker',s.broker],['MQTT security',s.security],['MQTT reconnects',Math.max(0,s.mqttJoins-1)],['Last MQTT command',s.lastCommand||'none']);
  if(s.problem&&s.mqtt!=='connected')rows.push(['MQTT problem',s.problem]);
  rows.push(['Free memory',(s.memory/1024).toFixed(1)+' KB'],['Last restart',s.restart],['MAC address',s.mac],['Sketch built',s.built]);
  $('info').replaceChildren(...rows.flatMap(([k,v])=>{
    const t=document.createElement('dt'),d=document.createElement('dd');t.textContent=k;d.textContent=v;return[t,d]}));
}
function pill(id,text,cls){$(id).textContent=text;$(id).className=cls}
async function refresh(){
  if(busy||document.hidden)return;
  try{
    const s=await(await fetch('/status',{signal:AbortSignal.timeout(6000)})).json();
    if(busy)return;
    pill('wifi',s.wifi==='online'?s.network:s.wifi==='hotspot'?'Setup hotspot':'Connecting to Wi-Fi',s.wifi==='online'?'ok':'');
    pill('mqtt','MQTT '+s.mqtt,s.mqtt==='connected'?'ok':s.mqtt==='off'?'':'bad');
    showLight(s.light,s.effect);showInfo(s);
    document.querySelector('[name=s][value="'+s.speed+'"]').checked=true;
  }catch(e){if(!busy)pill('wifi','Fogger not responding','bad')}
}
refresh();setInterval(refresh,5000);
</script></main></body></html>)HTML";
