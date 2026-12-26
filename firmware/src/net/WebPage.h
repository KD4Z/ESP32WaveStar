#pragma once
// The configuration and control page, one self-contained HTML document served from flash.
static const char WEB_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESPWaveStar</title>
<style>
:root{--bg:#0a0e13;--card:#131a22;--card2:#1c2632;--edge:#2a3647;--text:#e8eef4;--dim:#8896a8;--teal:#2dd4bf;--green:#22c55e;--red:#ef4444;--amber:#f59e0b}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:15px/1.45 system-ui,Segoe UI,Roboto,sans-serif}
main{max-width:860px;margin:0 auto;padding:16px}h1{font-size:20px;margin:6px 0 14px;display:flex;align-items:center;gap:10px}
h2{font-size:13px;letter-spacing:.08em;text-transform:uppercase;color:var(--dim);margin:0 0 12px}
.card{background:var(--card);border-radius:14px;padding:16px;margin-bottom:14px}
.pill{font-size:12px;padding:3px 10px;border-radius:99px;background:var(--card2);color:var(--dim)}
.pill.on{background:#0e3b26;color:var(--green)}.pill.busy{background:#3d2a07;color:var(--amber)}.pill.bad{background:#4a1515;color:#f08a8a}
.row{display:flex;flex-wrap:wrap;gap:10px;align-items:center}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:12px 18px}
label{display:block;font-size:13px;color:var(--dim);margin-bottom:3px}
input,select{width:100%;background:var(--card2);color:var(--text);border:1px solid var(--edge);border-radius:9px;padding:9px 11px;font:inherit}
input[type=checkbox]{width:auto;margin-right:8px;transform:scale(1.2)}.chk{display:flex;align-items:center;padding-top:22px}
input:disabled{opacity:.4;cursor:not-allowed}input:focus,select:focus{outline:2px solid var(--teal);border-color:transparent}
button{border:0;border-radius:10px;padding:10px 18px;font:inherit;font-weight:600;color:#fff;background:#2a3647;cursor:pointer}
button.go{background:#15803d}button.stop{background:#b91c1c}button.pri{background:#0e7c70}button:active{filter:brightness(1.2)}
.hint{font-size:12px;color:var(--dim);margin-top:3px}.warn{background:#3d2a07;color:#fbbf24;border-radius:10px;padding:10px 14px;margin-bottom:14px;display:none}
pre{background:#080b0f;border-radius:10px;padding:12px;overflow:auto;max-height:220px;font-size:12px;margin:0;color:#9fb0c3}
.kv{display:grid;grid-template-columns:auto 1fr;gap:2px 14px;font-size:13px}.kv span:nth-child(odd){color:var(--dim)}
#msg,#favmsg,#macmsg{margin-left:10px;font-size:13px}
table{width:100%;border-collapse:collapse}th{font-size:12px;color:var(--dim);font-weight:400;text-align:left;padding:0 4px 4px}td{padding:3px 4px}td input{padding:6px 8px;font-size:13px}
td:nth-child(5) input{min-width:230px}
#favt{table-layout:fixed;min-width:680px}#favt td input:not([type=checkbox]){width:100%!important;box-sizing:border-box!important;min-width:0}td input[type=checkbox]{transform:scale(1.2);margin:0 0 0 6px}button.ib{padding:5px 10px;font-size:13px}
</style></head><body><main>
<h1>ESPWaveStar <span class="pill" id="link">&hellip;</span></h1>
<div class="warn" id="warn">No web password is set. Anyone on your network can change these settings; set one under Device.</div>

<div class="card"><h2>Call</h2>
<div class="row"><input id="callnode" inputmode="numeric" placeholder="Node number" style="max-width:200px">
<button class="go" onclick="cmd('connect',v('callnode'))">Connect</button>
<button class="stop" onclick="cmd('disconnect')">Disconnect</button>
<button onclick="cmd('mute')" id="mutebtn">Mute</button></div>
<div class="kv" style="margin-top:14px" id="stat"></div></div>

<form id="cfg" class="card" onsubmit="return save(event)"><h2>Station</h2><div class="grid" id="f_station"></div>
<h2 style="margin-top:20px">Calls &amp; authentication</h2><div class="grid" id="f_calls"></div>
<h2 style="margin-top:20px">Audio &amp; controls</h2><div class="grid" id="f_audio"></div>
<h2 style="margin-top:20px">Schedule</h2><div class="hint" style="margin:-4px 0 10px">Connect to a node at a local time, or restart the device. At the end of the stay the node is dropped and, if the device was linked when the event began, the previous node is redialled. A dropped scheduled link is redialled by the auto-reconnect rules even when that setting is off. Set the time zone under Device. On the device: Settings &rarr; Schedule, in either position.</div><div class="grid" id="f_sched"></div>
<h2 style="margin-top:20px">Software update</h2><div class="grid" id="f_upd"></div>
<div class="row" style="margin-top:10px"><button type="button" onclick="updCheck()">Check for updates</button><span id="updmsg"></span></div><div id="updlist" style="margin-top:8px"></div>
<h2 style="margin-top:20px">Device</h2><div class="grid" id="f_device"></div>
<div class="row" style="margin-top:18px"><button class="pri" type="submit">Save</button><span id="msg"></span></div></form>

<div class="card"><h2>Favorites</h2>
<div class="hint" style="margin:-4px 0 12px">Nodes are added here when a call connects, newest first. Tick Keep to make a favorite: kept nodes stay at the top and are never dropped when the list is full (16). On the device, press and hold the digit display to open the list. Callsign, server, description and location come from the AllStarLink node listing; you can edit any of them.</div>
<div style="overflow-x:auto"><table id="favt"></table></div>
<div class="row" style="margin-top:12px"><button onclick="favAdd()">Add node</button><button onclick="favLook()">Look up callsigns</button><button class="pri" onclick="favSave()">Save favorites</button><button onclick="favExport()">Export</button><button onclick="$('favfile').click()">Import</button><input type="file" id="favfile" accept=".json,.txt,.tsv,application/json,text/plain" style="display:none" onchange="favImport(this)"><span id="favmsg"></span></div></div>

<div class="card"><h2>Macros</h2>
<div class="hint" style="margin:-4px 0 12px">DTMF digit strings to send to the node you are linked to. On the device, press and hold the digit display while linked and tap one. Digits: 0-9 * # A-D (up to 20); description up to 20 characters; 16 macros.</div>
<div style="overflow-x:auto"><table id="mact"></table></div>
<div class="row" style="margin-top:12px"><button onclick="macAdd()">Add macro</button><button class="pri" onclick="macSave()">Save macros</button><span id="macmsg"></span></div></div>

<div class="card"><h2>Wi-Fi networks</h2>
<div class="hint" style="margin:-4px 0 12px">Up to four networks, tried from the top, 10 seconds each; a disabled one is kept but skipped. At least one must stay enabled. Passwords are never shown: leave the box empty to keep the stored one, or tick Open for a network without a password. Changes take effect at the next restart. <span id="wfnow"></span></div>
<div style="overflow-x:auto"><table id="wft"></table></div>
<div class="hint" style="margin-top:8px">Open Network: tick it for a network with no password (the password box is greyed out). Leave it unticked and the password box empty to keep the stored password; a new network needs a password or Open Network.</div>
<div class="row" style="margin-top:12px"><button id="wfadd" onclick="wfAdd()">Add network</button><button class="pri" onclick="wfSave()">Save networks</button><span id="wfmsg"></span></div></div>

<div class="card"><h2>Link map</h2><div class="row" style="margin:0 0 8px"><button type="button" id="mapbtn" onclick="mapToggle()">Load link map: off</button></div><div id="mapnote" class="hint" style="margin:-4px 0 8px"></div><div style="position:relative"><svg id="map" viewBox="0 0 900 560" style="width:100%;height:auto;display:none"></svg><div id="maptip" style="position:absolute;display:none;pointer-events:none;background:#1c2632;border:1px solid #2dd4bf;border-radius:6px;padding:4px 8px;font-size:12px;white-space:nowrap;z-index:5"></div></div></div>

<div class="card"><h2>Diagnostics</h2><div class="row" style="margin-bottom:12px">
<button onclick="cmd('loopback')">Mic &rarr; speaker test</button><button onclick="cmd('reboot')">Restart</button>
<button onclick="if(confirm('Forget all stored Wi-Fi networks, restart and open the setup portal?'))cmd('forgetwifi')">Forget Wi-Fi</button></div>
<pre id="log"></pre></div></main>
<script>
const F={station:[['callsign','Callsign','text'],['node','Your node number','text','The AllStarLink node number this device calls from. Application Authentication (AA): only used to pick the IAX secret'],['nodePassword','Node password','secret','Only needed to register with allstarlink.org']],
calls:[['authMode','Connection type','sel',['Standard IAX2 (your own node)','AA (Application Auth)']],['aslUser','Portal callsign for Application Authentication (AA)','text','Your allstarlink.org login. Not the node settings below'],['aslPass','Portal password for Application Authentication (AA)','secret','Your allstarlink.org website password'],['iaxUser','IAX user','text','Standard IAX2 only. "radio" for most public nodes'],['iaxSecret','IAX secret','secret','Standard IAX2: the node secret, blank if none. Application Authentication (AA): the changed allstar-public secret of your own node, the Station node number, sent only when you call that node'],['hubHost','Fixed server (optional)','text','host or host:port. Calls this server for every node instead of looking the node up'],['defaultNode','Default node','text','Used by Redial on the device'],['dirDomain','Directory domain','text'],['legacyFallback','Legacy login fallback for Application Authentication (AA)','bool','If a node refuses Application Authentication (AA), retry once with the old Web Transceiver login (older ASL2 nodes). The display then shows Connected-WT. AllStarLink retires the old login about 2027-06-03'],['allowPlaintext','Accept plaintext authentication','bool','Sends the secret unencrypted. Only if the node offers nothing else'],['registerAsl','Register with allstarlink.org','bool','Makes this node number point to this device']],
audio:[['volume','Speaker volume (0-100)','num'],['micGain','Microphone gain (0-100)','num'],['micChannel','Microphone mode','sel',['Top only','Bottom only','Sum (top + bottom)','Difference (top - bottom, noise cancel)']],['micTrim','Bottom microphone trim (0-100, 50 = 0 dB, +/-6 dB)','num','Balances the two microphones for Sum and Difference'],['pttLatch','Latching talk button','bool','Tap to talk, tap to stop'],['keyBeeps','Key beeps','bool'],['autoReconnect','Auto reconnect','bool','Redial the last node when the link drops: every 5 s for 10 tries, then every 60 s for 10 tries, then every 10 minutes'],['macroKeep','Keep the macro list open','bool','After a macro is sent from the device, leave the list open so another can be sent at once'],['pttLock','Lock Screen during PTT (portrait)','bool','Pressing the talk button while upright locks the touch screen; turning the device to landscape unlocks'],['eq1','TX equalizer 200 Hz (0-100, 50 = flat)','num'],['eq2','TX equalizer 500 Hz','num'],['eq3','TX equalizer 1 kHz','num'],['eq4','TX equalizer 2 kHz','num'],['eq5','TX equalizer 3.2 kHz','num'],['txTimeoutS','Transmit time-out (s, 0 = off)','num'],['jitterMin','Receive buffer min (x20 ms)','num'],['jitterMax','Receive buffer max (x20 ms)','num']],
sched:[1,2,3,4,5,6].map(i=>['ev'+i,'Event '+i,'ev']),
upd:[['updUrl','Release list URL','text','Leave empty for the releases of this project (https://api.github.com/repos/KD4Z/ESP32WaveStar/releases). Save before checking'],['updPre','Offer pre-releases','bool'],['updUnsigned','Allow releases without a checksum file','bool','Every release comes with a .sha256 file that is checked before the new image is used. Tick this only to install an older release that has none']],
device:[['brightness','Screen brightness (5-100)','num'],['dimSeconds','Dim after (s, 0 = never)','num'],['saverMin','Screen saver after (min: 0 = off, 5, 15 or 30)','num'],['tz','Time zone','tz','Used by the screen saver clock and the schedule. Pick one, or type a POSIX time zone string'],['hostname','Host name','text','Takes effect after a restart'],['adminPass','Web password','secret','User name is "admin"']]};
const $=id=>document.getElementById(id),v=id=>$(id).value;
function build(){for(const g in F){let h='';for(const f of F[g]){const[k,l,t,x]=f;let hint=(t==='sel'?'':x)?'<div class="hint">'+(t==='sel'?'':x)+'</div>':'';
if(t==='tz')h+=tzRow(k,l,x);else if(t==='ev')h+=evRow(k,l);else if(t==='bool')h+=`<div><label class="chk"><input type="checkbox" id="c_${k}">${l}</label>${hint}</div>`;
else if(t==='sel')h+=`<div><label>${l}</label><select id="c_${k}">${x.map((o,i)=>`<option value="${i}">${o}</option>`).join('')}</select></div>`;
else if(t==='secret')h+=`<div><label>${l}</label><input type="password" id="c_${k}" autocomplete="new-password"><div class="hint" id="h_${k}">${x||''}</div><label style="margin-top:4px"><input type="checkbox" id="x_${k}">clear</label></div>`;
else h+=`<div><label>${l}</label><input id="c_${k}" ${t==='num'?'inputmode="numeric"':''}>${hint}</div>`}$('f_'+g).innerHTML=h}}
const EVK=['ev1','ev2','ev3','ev4','ev5','ev6'],DURS=[[0,'Unlimited'],[5,'5 min'],[10,'10 min'],[15,'15 min'],[30,'30 min'],[45,'45 min'],[60,'1 hour'],[90,'90 min'],[120,'2 hours'],[180,'3 hours'],[240,'4 hours'],[480,'8 hours'],[720,'12 hours'],[1440,'24 hours']];
const TZS=[['US Eastern','EST5EDT,M3.2.0,M11.1.0'],['US Central','CST6CDT,M3.2.0,M11.1.0'],['US Mountain','MST7MDT,M3.2.0,M11.1.0'],['US Mountain, no DST (Arizona)','MST7'],['US Pacific','PST8PDT,M3.2.0,M11.1.0'],['Alaska','AKST9AKDT,M3.2.0,M11.1.0'],['Hawaii','HST10'],['UTC','GMT0'],['UK / Ireland','GMT0BST,M3.5.0/1,M10.5.0'],['Central Europe','CET-1CEST,M3.5.0,M10.5.0/3'],['Eastern Europe','EET-2EEST,M3.5.0/3,M10.5.0/4'],['Japan','JST-9'],['Australia Eastern','AEST-10AEDT,M10.1.0,M4.1.0/3'],['New Zealand','NZST-12NZDT,M9.5.0,M4.1.0/3']];
function tzRow(k,l,x){return `<div><label>${l}</label><select id="z_${k}" onchange="if(this.value)$('c_${k}').value=this.value"><option value="">Custom (type below)</option>${TZS.map(z=>`<option value="${z[1]}">${z[0]}</option>`).join('')}</select><input id="c_${k}" style="margin-top:6px" oninput="tzSel('${k}')"><div class="hint">${x}</div></div>`}
function tzSel(k){const s=$('z_'+k),v=$('c_'+k).value;s.value=[...s.options].some(o=>o.value===v)?v:''}
function evRow(k,l){return `<div style="border:1px solid var(--edge);border-radius:10px;padding:8px 10px"><label>${l}</label><div class="row"><label class="chk"><input type="checkbox" id="e_${k}_on">On</label><input type="time" id="e_${k}_t" value="00:00" style="max-width:120px"><select id="e_${k}_a" style="max-width:130px"><option value="c">Connect</option><option value="r">Restart</option></select><input id="e_${k}_n" inputmode="numeric" placeholder="Node" style="max-width:110px"><select id="e_${k}_d" style="max-width:120px">${DURS.map(d=>`<option value="${d[0]}">${d[1]}</option>`).join('')}</select></div><input type="hidden" id="c_${k}"></div>`}
function evFill(k){const p=($('c_'+k).value||'').split(',');$('e_'+k+'_on').checked=p[0]==='1';$('e_'+k+'_t').value=p[1]||'00:00';$('e_'+k+'_a').value=p[2]==='r'?'r':'c';$('e_'+k+'_n').value=p[3]||'';
let d=+p[4]||0;const s=$('e_'+k+'_d');if(![...s.options].some(o=>+o.value===d)){s.add(new Option(d+' min',d))}s.value=d}
function evPack(k){const n=$('e_'+k+'_n').value.trim(),t=$('e_'+k+'_t').value||'00:00';$('c_'+k).value=(!n&&$('e_'+k+'_a').value==='c'&&!$('e_'+k+'_on').checked&&t==='00:00')?'':[$('e_'+k+'_on').checked?1:0,t,$('e_'+k+'_a').value,n,$('e_'+k+'_d').value].join(',')}
function kv(t){const o={};t.split('\n').forEach(l=>{const i=l.indexOf('=');if(i>0)o[l.slice(0,i)]=l.slice(i+1)});return o}
async function load(){const c=kv(await(await fetch('/api/config')).text());for(const g in F)for(const[k,,t]of F[g]){const e=$('c_'+k);
if(t==='bool')e.checked=c[k]==='1';else if(t==='secret'){e.value='';e.placeholder=c[k+'_set']==='1'?'(set - leave blank to keep)':'(not set)';$('x_'+k).checked=false}else e.value=c[k]??''}
EVK.forEach(evFill);tzSel('tz');$('warn').style.display=c.adminPass_set==='1'?'none':'block';sync()}
// Application Authentication (AA, ASL002) signs in with the portal login, so the node and IAX user settings do nothing: grey them (their values are still saved)
function sync(){const ap=$('c_authMode').value==='1';for(const k of['nodePassword','iaxUser','allowPlaintext']){$('c_'+k).disabled=ap;const x=$('x_'+k);if(x)x.disabled=ap;$('c_'+k).closest('div').style.opacity=ap?.4:1}}
async function save(ev){ev.preventDefault();EVK.forEach(evPack);let b='';for(const g in F)for(const[k,,t]of F[g]){const e=$('c_'+k);
if(t==='bool')b+=k+'='+(e.checked?1:0)+'\n';else{b+=k+'='+e.value.replace(/\n/g,' ')+'\n';if(t==='secret'&&$('x_'+k).checked)b+=k+'_clear=1\n'}}
const r=await fetch('/api/config',{method:'POST',body:b});const m=$('msg');m.textContent=r.ok?'Saved':await r.text();m.style.color=r.ok?'#22c55e':'#f08a8a';if(r.ok)load();return false}
async function updCheck(){$('updmsg').textContent='checking...';$('updlist').innerHTML='';const r=await fetch('/api/cmd',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'name=updcheck&arg='});const t=await r.text();
if(!r.ok){$('updmsg').textContent=t;return}const k=kv(t),rel=t.split('\n').filter(l=>l.startsWith('release=')).map(l=>l.slice(8).split('\t'));
$('updmsg').textContent=(k.newer==='1'?'Running '+k.current+'. Newer release available: '+k.latest:'You are running the latest version ('+k.current+')');
$('updlist').innerHTML=rel.map(x=>`<div class="row" style="margin:4px 0"><span style="min-width:120px">${esc(x[0])}${x[1]==='1'?' (pre)':''}</span><span>${esc(x[2]||'')}</span><button type="button" onclick="updGo('${esc(x[0])}')">Install</button></div>`).join('')||'<span class="hint">No release has an image for this board.</span>'}
async function updGo(tag){if(!confirm('Install '+tag+'? The device restarts when it is done.'))return;const r=await fetch('/api/cmd',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'name=update&arg='+encodeURIComponent(tag)});$('updmsg').textContent=await r.text()}
async function cmd(n,a){const r=await fetch('/api/cmd',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'name='+n+'&arg='+encodeURIComponent(a||'')});if(!r.ok)alert(await r.text())}
async function poll(){try{const s=kv(await(await fetch('/api/status')).text());const L=$('link');L.textContent=s.link+(s.auth&&s.link==='Connected'?' · '+({app:'AppAuth',legacy:'Web Transceiver',iax:'IAX2'})[s.auth]:'');L.className='pill '+(s.link==='Connected'?'on':(/Calling|Looking|Signing/.test(s.link)?'busy':(s.link==='Call failed'?'bad':'')));
$('mutebtn').textContent=s.muted==='1'?'Unmute':'Mute';
const rows=[['Node',s.node||'-'],['Login',({app:'AppAuth',legacy:'Web Transceiver',iax:'IAX2 user/secret'})[s.auth]||'-'],['Detail',s.status||'-'],['Receiving',s.rx==='1'?'yes':'no'],['Transmitting',s.tx==='1'?'yes':'no'],['Round trip',s.rtt+' ms'],['Jitter',s.jitterMs+' ms, buffer '+s.jitterFrames+'/'+s.jitterTarget+' frames, late '+s.late+', concealed '+s.concealed],['Voice frames',s.voiceRx+' in, '+s.voiceTx+' out, '+s.retrans+' retransmits'],['Wi-Fi',s.ip+' ('+s.rssi+' dBm)'],['Registration',s.reg],['Hardware','board '+s.board+', DAC '+s.dac+', mic ADC '+s.adc+', touch '+s.touch],['Memory',s.heap+' B heap, '+s.psram+' B PSRAM'],['Uptime / version',s.uptime+' s, v'+s.build+' ('+s.version+') built '+s.built]];
$('stat').innerHTML=rows.map(r=>`<span>${r[0]}</span><span>${r[1]}</span>`).join('');$('log').textContent=await(await fetch('/api/log')).text();drawMap(s)}catch(e){}}
const esc=s=>String(s).replace(/&/g,'&amp;').replace(/"/g,'&quot;').replace(/</g,'&lt;');
let FAV=[];const FC=['node','label','server','desc','loc'];
function favRender(){$('favt').innerHTML='<tr><th style="width:44px">Keep</th><th style="width:78px"></th><th style="width:76px">Node</th><th style="width:84px">Callsign</th><th style="width:88px">Server</th><th>Description</th><th style="width:110px">Location</th><th style="width:112px"></th></tr>'+FAV.map((e,i)=>`<tr><td><input type="checkbox" ${e.keep?'checked':''} onchange="FAV[${i}].keep=this.checked"></td><td><button class="ib go" onclick="favGo(${i})">Connect</button></td>`+FC.map(k=>`<td><input value="${esc(e[k])}" ${k==='node'?'inputmode="numeric" maxlength="8"':k==='server'?'':''} oninput="FAV[${i}].${k}=this.value"></td>`).join('')+`<td style="white-space:nowrap"><button class="ib" onclick="favMove(${i},-1)">&uarr;</button> <button class="ib" onclick="favMove(${i},1)">&darr;</button> <button class="ib stop" onclick="FAV.splice(${i},1);favRender()">&times;</button></td></tr>`).join('')}
function favGo(i){const n=(FAV[i].node||'').trim();if(!/^\d{1,8}$/.test(n)){alert('Not a node number');return}$('callnode').value=n;cmd('connect',n)}
function favMove(i,d){const j=i+d;if(j<0||j>=FAV.length)return;[FAV[i],FAV[j]]=[FAV[j],FAV[i]];favRender()}
function favAdd(){if(FAV.length>=16){alert('The list holds 16 nodes');return}FAV.push({node:'',label:'',keep:true,server:'',desc:'',loc:''});favRender()}
async function favLoad(){const t=await(await fetch('/api/favorites')).text();FAV=t.split('\n').filter(l=>l).map(l=>{const f=l.split('\t');return{node:f[0]||'',label:f[1]||'',keep:f[2]==='1',server:f[3]||'',desc:f[4]||'',loc:f[5]||''}});favRender()}
function favExport(){const j=JSON.stringify({wavestar:'favorites',nodes:FAV.filter(e=>e.node.trim()).map(e=>({node:e.node.trim(),label:e.label,keep:!!e.keep,server:e.server,desc:e.desc,loc:e.loc}))},null,1);
const u=URL.createObjectURL(new Blob([j],{type:'application/json'})),a=document.createElement('a');a.href=u;a.download='wavestar-favorites.json';document.body.appendChild(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(u),1000);favMsg('Exported '+FAV.length,true)}
function favImport(inp){const f=inp.files[0];inp.value='';if(!f)return;const r=new FileReader();r.onload=()=>{let L;try{const t=String(r.result).trim();
if(t[0]==='{'||t[0]==='['){let o=JSON.parse(t);if(!Array.isArray(o))o=o.nodes;L=o.map(e=>({node:String(e.node||'').trim(),label:String(e.label||''),keep:!!e.keep,server:String(e.server||''),desc:String(e.desc||''),loc:String(e.loc||'')}))}
else L=t.split('\n').filter(l=>l.trim()).map(l=>{const c=l.replace(/\r$/,'').split('\t');return{node:(c[0]||'').trim(),label:c[1]||'',keep:c[2]==='1',server:c[3]||'',desc:c[4]||'',loc:c[5]||''}});
L=L.filter(e=>/^\d{1,8}$/.test(e.node))}catch(x){favMsg('Not a favorites file: '+x.message,false);return}
if(!L.length){favMsg('No nodes found in that file',false);return}
const cut=L.length>16;FAV=L.slice(0,16);favRender();favMsg('Imported '+FAV.length+(cut?' (first 16 of '+L.length+')':'')+'. Save to keep them.',!cut)};r.readAsText(f)}
function favMsg(t,ok){const m=$('favmsg');m.textContent=t;m.style.color=ok?'#22c55e':'#f08a8a'}
async function favSave(){const b=FAV.filter(e=>e.node.trim()).map(e=>[e.node.trim(),e.label,e.keep?1:0,e.server,e.desc,e.loc].map(x=>String(x).replace(/[\t\r\n]/g,' ')).join('\t')).join('\n')+'\n';
const r=await fetch('/api/favorites',{method:'POST',body:b});const t=await r.text();favMsg(r.ok?(t==='ok'?'Saved':'Saved. '+t):t,r.ok);if(r.ok)favLoad()}
// asks the AllStarLink node listing from this browser (it allows that); only empty fields are filled, nothing is saved until Save
async function favLook(){let n=0,bad=0;favMsg('Looking up\u2026',true);
for(const e of FAV){if(!/^\d{1,8}$/.test(e.node)||(e.label&&e.server&&e.desc&&e.loc))continue;
try{const r=await fetch('https://stats.allstarlink.org/api/stats/'+e.node);if(!r.ok){bad++;continue}const j=(await r.json()).node||{},sv=j.server||{},t=x=>String(x||'').trim();
const fr=t(j.node_frequency),si=t(sv.SiteName);
if(!e.label)e.label=t(j.callsign);if(!e.server)e.server=t(sv.Server_Name);if(!e.desc)e.desc=fr&&si&&fr!==si?fr+' - '+si:(fr||si);if(!e.loc)e.loc=t(sv.Location);n++}catch(x){bad++}}
favRender();favMsg('Looked up '+n+(bad?', '+bad+' not found':'')+'. Save to keep them.',bad===0)}
let MAC=[];
function macRender(){$('mact').innerHTML='<tr><th style="width:84px"></th><th>Description</th><th style="width:230px">DTMF digits</th><th style="width:150px"></th></tr>'+MAC.map((e,i)=>`<tr><td><button class="ib" onclick="macMove(${i},-1)">&uarr;</button><button class="ib" onclick="macMove(${i},1)">&darr;</button></td><td><input maxlength="20" value="${esc(e.desc)}" oninput="MAC[${i}].desc=this.value"></td><td><input maxlength="20" value="${esc(e.digits)}" oninput="MAC[${i}].digits=this.value.toUpperCase()"></td><td><button class="ib" onclick="cmd('dtmfs',MAC[${i}].digits)">Send</button><button class="ib" onclick="MAC.splice(${i},1);macRender()">Delete</button></td></tr>`).join('')}
function macMove(i,d){const j=i+d;if(j<0||j>=MAC.length)return;[MAC[i],MAC[j]]=[MAC[j],MAC[i]];macRender()}
function macAdd(){if(MAC.length>=16){alert('The list holds 16 macros');return}MAC.push({desc:'',digits:''});macRender()}
function macMsg(t,ok){const m=$('macmsg');m.textContent=t;m.style.color=ok?'#22c55e':'#f08a8a'}
async function macLoad(){const t=await(await fetch('/api/macros')).text();MAC=t.split('\n').filter(l=>l).map(l=>{const f=l.split('\t');return{desc:f[0]||'',digits:f[1]||''}});macRender()}
async function macSave(){const b=MAC.filter(e=>e.digits.trim()).map(e=>[e.desc,e.digits].map(x=>String(x).replace(/[\t\r\n]/g,' ')).join('\t')).join('\n')+'\n';
const r=await fetch('/api/macros',{method:'POST',body:b});const t=await r.text();macMsg(r.ok?(t==='ok'?'Saved':'Saved. '+t):t,r.ok);if(r.ok)macLoad()}
let WF=[];
function wfRender(){$('wft').innerHTML='<tr><th style="width:84px"></th><th style="width:70px;text-align:center">Enabled</th><th>Network name</th><th style="width:200px">Password</th><th style="width:90px;text-align:center">Open Network</th><th style="width:70px"></th></tr>'+WF.map((e,i)=>`<tr><td><button class="ib" onclick="wfMove(${i},-1)">&uarr;</button><button class="ib" onclick="wfMove(${i},1)">&darr;</button></td><td style="text-align:center"><input type="checkbox" style="margin:0" ${e.en?'checked':''} onchange="WF[${i}].en=this.checked"></td><td><input maxlength="32" value="${esc(e.ssid)}" oninput="WF[${i}].ssid=this.value"></td><td><input id="wfp${i}" type="password" maxlength="63" autocomplete="new-password" ${e.open?'disabled':''} placeholder="${e.pset?'(unchanged)':''}" oninput="WF[${i}].pass=this.value"></td><td style="text-align:center"><input type="checkbox" style="margin:0" ${e.open?'checked':''} onchange="wfOpen(${i},this.checked)"></td><td><button class="ib" onclick="WF.splice(${i},1);wfRender()">Delete</button></td></tr>`).join('');$('wfadd').disabled=WF.length>=4}
function wfOpen(i,on){WF[i].open=on;const p=$('wfp'+i);p.disabled=on;if(on){WF[i].pass='';p.value=''}}
function wfMove(i,d){const j=i+d;if(j<0||j>=WF.length)return;[WF[i],WF[j]]=[WF[j],WF[i]];wfRender()}
function wfAdd(){if(WF.length>=4)return;WF.push({ssid:'',pset:0,en:true,pass:'',open:false});wfRender()}
function wfMsg(t,ok){const m=$('wfmsg');m.textContent=t;m.style.color=ok?'#22c55e':'#f08a8a'}
async function wfLoad(){const t=await(await fetch('/api/wifi')).text();WF=t.split('\n').filter(l=>l).map(l=>{const f=l.split('\t');return{ssid:f[0]||'',pset:f[1]==='1',en:f[2]!=='0',pass:'',open:f[1]!=='1'}});wfRender();
try{const s=await(await fetch('/api/status')).text();const m=s.match(/^ssid=(.*)$/m);$('wfnow').textContent=m&&m[1]?'Connected to: '+m[1]+'.':''}catch(x){}}
async function wfSave(){if(!WF.some(e=>e.en&&e.ssid.trim())){wfMsg('Keep at least one network enabled',false);return}
const b=WF.filter(e=>e.ssid.trim()).map(e=>[e.ssid,e.pass,e.open&&!e.pass?'clear':'keep',e.en?'1':'0'].map(x=>String(x).replace(/[\t\r\n]/g,' ')).join('\t')).join('\n')+'\n';
const r=await fetch('/api/wifi',{method:'POST',body:b});const t=await r.text();wfMsg(r.ok?(t==='ok'?'Saved':'Saved. '+t):t,r.ok);if(r.ok)wfLoad()}
// Link map: this device -> the node we called (hub) -> every node the hub reports as linked. Entries are mode letter + node:
// T transceive, R receive only (monitor), C connecting.
// Callsign lookups for the map go through the device. The listing site answers a burst with HTTP 429, so ask one node at a time, back off when told to, and keep
// answers (also "unknown node") in localStorage so a reload does not ask again.
let NI={};try{NI=JSON.parse(localStorage.getItem('wsNI')||'{}')}catch(x){}
const NQ=[];let nbusy=false,nwait=0;
// NL[n] = {l:[node numbers n is linked to], t:time}: each node's own link list from the listing, so the map can walk past the hub.
// It is refreshed after 5 minutes; callsign-only lookups (force off) skip nodes whose callsign is known.
const NL={},TTL=300000;let LERR=0;   // LERR: when the device last failed to get an answer from the listing (0 = fine)
function nodeName(n,force){if((!force&&NI[n]!==undefined)||NQ.includes(n))return;NQ.push(n);nrun()}
function linkFresh(n,d){return NL[n]&&Date.now()-NL[n].t<(d>1?3*TTL:TTL)}   // deeper nodes are asked less often
async function nrun(){if(nbusy)return;nbusy=true;
// The device asks the listing for us (GET /api/stats?node=N): 202 = under way, ask again; 429 = slow down; the answer is small JSON
while(NQ.length){const n=NQ[0];if(Date.now()<nwait){await new Promise(r=>setTimeout(r,nwait-Date.now()));continue}
try{const r=await fetch('/api/stats?node='+n,{cache:'no-store'});
if(r.status===202){await new Promise(r=>setTimeout(r,1000));continue}
if(r.status===429){LERR=Date.now();nwait=Date.now()+Math.max(2,+r.headers.get('Retry-After')||8)*1000;continue}
NQ.shift();
if(r.ok){LERR=0;const j=await r.json();NI[n]=String(j.callsign||'').trim();
NL[n]={l:(j.links||[]).filter(x=>/^\d+$/.test(x)),t:Date.now()};
for(const m in j.names||{})if(NI[m]===undefined)NI[m]=String(j.names[m]).trim()}
else if(r.status===404){NI[n]='';NL[n]={l:[],t:Date.now()}}
else{LERR=Date.now();nwait=Date.now()+3000}   // device could not get an answer: this node is asked again on the next map draw
try{localStorage.setItem('wsNI',JSON.stringify(NI))}catch(x){}}
catch(x){NQ.shift();LERR=Date.now();nwait=Date.now()+3000}
await new Promise(r=>setTimeout(r,100))}
nbusy=false}
const DOTS=[];
// Off whenever the page loads (not stored): while off, nothing is fetched for the map
var MAPON=false,MAPS=null;
function mapToggle(){MAPON=!MAPON;$('mapbtn').textContent='Load link map: '+(MAPON?'on':'off');$('mapbtn').className=MAPON?'pri':'';drawMap.last='';if(MAPS)drawMap(MAPS)}
function drawMap(s){MAPS=s;const svg=$('map'),note=$('mapnote');
if(!MAPON){svg.style.display='none';note.textContent='The link map is off. Press the button to load it.';return}
if(s.link!=='Connected'){drawMap.last='';svg.style.display='none';note.textContent='Connect to a node to see the nodes linked to it.';return}
const L=(s.links||'').split(',').filter(x=>/^[A-Za-z]\d+$/.test(x.trim())).map(x=>({m:x.trim()[0].toUpperCase(),n:x.trim().slice(1)}));
const seen=new Set(),ls=L.filter(e=>e.n!==s.node&&!seen.has(e.n)&&seen.add(e.n));
nodeName(s.node);ls.forEach(e=>nodeName(e.n));
// Walk past the hub, breadth first, up to MAXD levels: each node's own link list (from the listing) gives the next ring. Each node
// is drawn once, under the first node found to list it; any other listing of it is a faint extra line. MAXN caps the whole map.
const MAXN=150,MAXD=3,known=new Set([s.node,...ls.map(e=>e.n)]),kid={},par={},dep={},extra=[],ek=new Set(),Q=ls.map(e=>e.n),mode={};
let tot=ls.length,nsub=0,pend=0,D=1;ls.forEach(e=>{dep[e.n]=1;par[e.n]=s.node;mode[e.n]=e.m});
for(let qi=0;qi<Q.length;qi++){const n=Q[qi],dn=dep[n],a=kid[n]=[];
if(dn<MAXD&&!linkFresh(n,dn)){pend++;nodeName(n,true)}
if(!NL[n])continue;
for(const m of NL[n].l){if(m===s.node||m===n||m===par[n])continue;
if(known.has(m)){const k=n<m?n+'-'+m:m+'-'+n;if(!ek.has(k)){ek.add(k);extra.push([n,m])}continue}
if(tot>=MAXN||dn>=MAXD)continue;known.add(m);par[m]=n;dep[m]=dn+1;a.push(m);Q.push(m);tot++;nsub++;D=Math.max(D,dn+1)}}
note.textContent=ls.length?ls.length+' node'+(ls.length>1?'s':'')+' linked to '+s.node+(nsub?', and '+nsub+' more further out ('+D+' level'+(D>1?'s':'')+')':'')+'. Inner ring: solid teal transceive, solid amber receive only, dotted grey still connecting. Outer rings (grey): from the AllStarLink listing, which nodes report every few minutes'+(pend?(LERR&&Date.now()-LERR<120000?' (the listing cannot be reached from the device just now, so only the nodes linked to '+s.node+' are shown; retrying)':' ('+pend+' still loading)'):'')+(tot>=MAXN?'; showing the first '+MAXN:'')+'.':'No link list received from '+s.node+' yet (it is sent every few seconds, and only by nodes that have other links).';
const sig=s.node+'|'+Q.map(n=>n+(mode[n]||'')+(NI[n]||'')+(par[n])).join()+extra.join();if(sig===drawMap.last)return;drawMap.last=sig;   // redrawing would drop a hover tooltip
const cx=450,cy=280,col={T:'#2dd4bf',R:'#f59e0b',C:'#8896a8'},N=ls.length,two=!nsub&&N>24,sm=N>16||nsub>0;let h='',d='';DOTS.length=0;
// The callsign (node number until it is known) is printed outward along the line from the hub; every node, inner ring included
const lab=(x,y,cx,cy,n,fs)=>{const a=Math.atan2(y-cy,x-cx),L=Math.cos(a)<0,deg=a*180/Math.PI+(L?180:0),t=esc(NI[n]||n);return `<text transform="translate(${x},${y}) rotate(${deg}) translate(${L?-13:13},0)" text-anchor="${L?'end':'start'}" dominant-baseline="central" fill="#ffffff" font-size="${fs}">${t}</text>`};
// Each inner node gets a wedge as wide as the number of nodes beyond it (at least 1); its own nodes share that wedge on the next ring
const wt={},W=n=>wt[n]=Math.max(1,(kid[n]||[]).reduce((a,m)=>a+W(m),0)),TW=ls.reduce((a,e)=>a+W(e.n),0),pos={};
const RX=nsub?385:330,RY=nsub?225:190,fs2=tot>70?0:9;
const place=(n,a0,a1,k)=>{const a=(a0+a1)/2,r=nsub?dep[n]/D:1;pos[n]=[cx+Math.cos(a)*RX*r*k,cy+Math.sin(a)*RY*r*k];let b=a0;for(const m of kid[n]||[]){const sp=(a1-a0)*wt[m]/wt[n];place(m,b,b+sp,1);b+=sp}};
let q0=-Math.PI/2;ls.forEach((e,i)=>{const sp=2*Math.PI*wt[e.n]/TW;place(e.n,q0,q0+sp,two&&i%2?0.62:1);q0+=sp});
const dot=(n,r,fs)=>{const [x,y]=pos[n],m=mode[n],c=col[m]||'#64748b',tip=n+(NI[n]?'  '+NI[n]:'')+'  ('+({T:'transceive',R:'receive only',C:'connecting'}[m]||'via '+par[n])+')';
DOTS.push([x,y,tip]);return `<g><circle cx="${x}" cy="${y}" r="${r}" fill="#0a0e13" stroke="${c}" stroke-width="2.5"/><circle cx="${x}" cy="${y}" r="14" fill="transparent"/>`+(fs?lab(x,y,cx,cy,n,fs):'')+'</g>'};
const line=(x1,y1,x2,y2,c,w,dash,op)=>`<line pointer-events="none" x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}" stroke="${c}" stroke-width="${w}" ${dash?'stroke-dasharray="'+dash+'"':''} opacity="${op}"/>`;
extra.forEach(([p,q])=>{if(pos[p]&&pos[q])h+=line(pos[p][0],pos[p][1],pos[q][0],pos[q][1],'#64748b',1,'2 4',.6)});
Q.forEach(n=>{const [x,y]=pos[n],pp=dep[n]>1?pos[par[n]]:[cx,cy];h+=dep[n]>1?line(pp[0],pp[1],x,y,'#64748b',1,'',.55):line(pp[0],pp[1],x,y,col[mode[n]]||col.C,sm?1.5:2,mode[n]==='C'?'5 4':'',.7)});
Q.forEach(n=>{d+=dep[n]>1?dot(n,4,fs2):dot(n,sm?6:9,sm?10:12)});h+=d;   // dots after all the lines, so no line sits over a dot and blocks its hover
h+=`<circle cx="${cx}" cy="${cy}" r="22" fill="#0e3b26" stroke="#22c55e" stroke-width="3"/><text x="${cx}" y="${cy+4}" text-anchor="middle" fill="#e8eef4" font-size="11" font-weight="700">${esc(s.node)}</text>`;
if(NI[s.node])h+=`<text x="${cx}" y="${cy+38}" text-anchor="middle" fill="#ffffff" font-size="11">${esc(NI[s.node])}</text>`;
h+=`<rect x="12" y="12" width="104" height="30" rx="8" fill="#1c2632" stroke="#2dd4bf"/><text x="64" y="32" text-anchor="middle" fill="#e8eef4" font-size="12">This device</text><line x1="116" y1="27" x2="${cx-20}" y2="${cy-8}" stroke="#22c55e" stroke-width="2"/>`;
svg.innerHTML=h;svg.style.display='block'}
// Own tooltip: the draw is repeated when callsigns arrive, which would cancel a browser title tooltip
$('map').addEventListener('mousemove',ev=>{const sv=$('map'),t=$('maptip'),m=sv.getScreenCTM();if(!m){return}
const pt=sv.createSVGPoint();pt.x=ev.clientX;pt.y=ev.clientY;const q=pt.matrixTransform(m.inverse());let best=null,bd=18*18;
for(const d of DOTS){const dx=d[0]-q.x,dy=d[1]-q.y,dd=dx*dx+dy*dy;if(dd<bd){bd=dd;best=d}}
if(!best){t.style.display='none';return}
const b=sv.parentNode.getBoundingClientRect();t.textContent=best[2];t.style.display='block';t.style.left=Math.max(0,Math.min(ev.clientX-b.left+12,b.width-t.offsetWidth-4))+'px';t.style.top=(ev.clientY-b.top+14)+'px'});
$('map').addEventListener('mouseleave',()=>{$('maptip').style.display='none'});
build();$('c_authMode').onchange=sync;load();favLoad();macLoad();wfLoad();poll();setInterval(poll,1500);
</script></body></html>)HTML";
