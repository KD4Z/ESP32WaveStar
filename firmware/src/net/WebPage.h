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
input:focus,select:focus{outline:2px solid var(--teal);border-color:transparent}
button{border:0;border-radius:10px;padding:10px 18px;font:inherit;font-weight:600;color:#fff;background:#2a3647;cursor:pointer}
button.go{background:#15803d}button.stop{background:#b91c1c}button.pri{background:#0e7c70}button:active{filter:brightness(1.2)}
.hint{font-size:12px;color:var(--dim);margin-top:3px}.warn{background:#3d2a07;color:#fbbf24;border-radius:10px;padding:10px 14px;margin-bottom:14px;display:none}
pre{background:#080b0f;border-radius:10px;padding:12px;overflow:auto;max-height:220px;font-size:12px;margin:0;color:#9fb0c3}
.kv{display:grid;grid-template-columns:auto 1fr;gap:2px 14px;font-size:13px}.kv span:nth-child(odd){color:var(--dim)}
#msg,#favmsg{margin-left:10px;font-size:13px}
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
<h2 style="margin-top:20px">Device</h2><div class="grid" id="f_device"></div>
<div class="row" style="margin-top:18px"><button class="pri" type="submit">Save</button><span id="msg"></span></div></form>

<div class="card"><h2>Favorites</h2>
<div class="hint" style="margin:-4px 0 12px">Nodes are added here when a call connects, newest first. Tick Keep to make a favorite: kept nodes stay at the top and are never dropped when the list is full (16). On the device, press and hold the digit display to open the list. Callsign, server, description and location come from the AllStarLink node listing; you can edit any of them.</div>
<div style="overflow-x:auto"><table id="favt"></table></div>
<div class="row" style="margin-top:12px"><button onclick="favAdd()">Add node</button><button onclick="favLook()">Look up callsigns</button><button class="pri" onclick="favSave()">Save favorites</button><button onclick="favExport()">Export</button><button onclick="$('favfile').click()">Import</button><input type="file" id="favfile" accept=".json,.txt,.tsv,application/json,text/plain" style="display:none" onchange="favImport(this)"><span id="favmsg"></span></div></div>

<div class="card"><h2>Link map</h2><div id="mapnote" class="hint" style="margin:-4px 0 8px"></div><div style="position:relative"><svg id="map" viewBox="0 0 900 560" style="width:100%;height:auto;display:none"></svg><div id="maptip" style="position:absolute;display:none;pointer-events:none;background:#1c2632;border:1px solid #2dd4bf;border-radius:6px;padding:4px 8px;font-size:12px;white-space:nowrap;z-index:5"></div></div></div>

<div class="card"><h2>Diagnostics</h2><div class="row" style="margin-bottom:12px">
<button onclick="cmd('loopback')">Mic &rarr; speaker test</button><button onclick="cmd('reboot')">Restart</button>
<button onclick="if(confirm('Forget the Wi-Fi network and open the setup portal?'))cmd('forgetwifi')">Forget Wi-Fi</button></div>
<pre id="log"></pre></div></main>
<script>
const F={station:[['callsign','Callsign','text'],['node','Your node number','text','The AllStarLink node number this device calls from. Web Transceiver: only used to pick the IAX secret'],['nodePassword','Node password','secret','Only needed to register with allstarlink.org']],
calls:[['authMode','Connection type','sel',['Standard IAX2 (your own node)','Web Transceiver (AllStarLink portal login)']],['aslUser','Portal callsign (Web Transceiver)','text','Your allstarlink.org login. Not the node settings below'],['aslPass','Portal password (Web Transceiver)','secret','Your allstarlink.org website password'],['iaxUser','IAX user','text','Standard IAX2 only. "radio" for most public nodes'],['iaxSecret','IAX secret','secret','Standard IAX2: the node secret, blank if none. Web Transceiver: the changed allstar-public secret of your own node, the Station node number, sent only when you call that node'],['hubHost','Fixed server (optional)','text','host or host:port. Calls this server for every node instead of looking the node up'],['defaultNode','Default node','text','Used by Redial on the device'],['dirDomain','Directory domain','text'],['allowPlaintext','Accept plaintext authentication','bool','Sends the secret unencrypted. Only if the node offers nothing else'],['registerAsl','Register with allstarlink.org','bool','Makes this node number point to this device']],
audio:[['volume','Speaker volume (0-100)','num'],['micGain','Microphone gain (0-100)','num'],['micChannel','Microphone','sel',['MIC1','MIC2','Both']],['pttLatch','Latching talk button','bool','Tap to talk, tap to stop'],['keyBeeps','Key beeps','bool'],['pttLock','Lock screen on hardware talk button (portrait)','bool','Pressing the talk button while upright locks the touch screen; turning the device to landscape unlocks'],['eq1','TX equalizer 200 Hz (0-100, 50 = flat)','num'],['eq2','TX equalizer 500 Hz','num'],['eq3','TX equalizer 1 kHz','num'],['eq4','TX equalizer 2 kHz','num'],['eq5','TX equalizer 3.2 kHz','num'],['txTimeoutS','Transmit time-out (s, 0 = off)','num'],['jitterMin','Receive buffer min (x20 ms)','num'],['jitterMax','Receive buffer max (x20 ms)','num']],
device:[['brightness','Screen brightness (5-100)','num'],['dimSeconds','Dim after (s, 0 = never)','num'],['hostname','Host name','text','Takes effect after a restart'],['adminPass','Web password','secret','User name is "admin"']]};
const $=id=>document.getElementById(id),v=id=>$(id).value;
function build(){for(const g in F){let h='';for(const f of F[g]){const[k,l,t,x]=f;let hint=(t==='sel'?'':x)?'<div class="hint">'+(t==='sel'?'':x)+'</div>':'';
if(t==='bool')h+=`<div><label class="chk"><input type="checkbox" id="c_${k}">${l}</label>${hint}</div>`;
else if(t==='sel')h+=`<div><label>${l}</label><select id="c_${k}">${x.map((o,i)=>`<option value="${i}">${o}</option>`).join('')}</select></div>`;
else if(t==='secret')h+=`<div><label>${l}</label><input type="password" id="c_${k}" autocomplete="new-password"><div class="hint" id="h_${k}">${x||''}</div><label style="margin-top:4px"><input type="checkbox" id="x_${k}">clear</label></div>`;
else h+=`<div><label>${l}</label><input id="c_${k}" ${t==='num'?'inputmode="numeric"':''}>${hint}</div>`}$('f_'+g).innerHTML=h}}
function kv(t){const o={};t.split('\n').forEach(l=>{const i=l.indexOf('=');if(i>0)o[l.slice(0,i)]=l.slice(i+1)});return o}
async function load(){const c=kv(await(await fetch('/api/config')).text());for(const g in F)for(const[k,,t]of F[g]){const e=$('c_'+k);
if(t==='bool')e.checked=c[k]==='1';else if(t==='secret'){e.value='';e.placeholder=c[k+'_set']==='1'?'(set - leave blank to keep)':'(not set)';$('x_'+k).checked=false}else e.value=c[k]??''}
$('warn').style.display=c.adminPass_set==='1'?'none':'block';sync()}
// Web Transceiver signs in with the portal login, so the node and IAX user settings do nothing: grey them (their values are still saved)
function sync(){const wt=$('c_authMode').value==='1';for(const k of['nodePassword','iaxUser','allowPlaintext']){$('c_'+k).disabled=wt;const x=$('x_'+k);if(x)x.disabled=wt;$('c_'+k).closest('div').style.opacity=wt?.4:1}}
async function save(ev){ev.preventDefault();let b='';for(const g in F)for(const[k,,t]of F[g]){const e=$('c_'+k);
if(t==='bool')b+=k+'='+(e.checked?1:0)+'\n';else{b+=k+'='+e.value.replace(/\n/g,' ')+'\n';if(t==='secret'&&$('x_'+k).checked)b+=k+'_clear=1\n'}}
const r=await fetch('/api/config',{method:'POST',body:b});const m=$('msg');m.textContent=r.ok?'Saved':await r.text();m.style.color=r.ok?'#22c55e':'#f08a8a';if(r.ok)load();return false}
async function cmd(n,a){const r=await fetch('/api/cmd',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'name='+n+'&arg='+encodeURIComponent(a||'')});if(!r.ok)alert(await r.text())}
async function poll(){try{const s=kv(await(await fetch('/api/status')).text());const L=$('link');L.textContent=s.link;L.className='pill '+(s.link==='Connected'?'on':(/Calling|Looking|Signing/.test(s.link)?'busy':(s.link==='Call failed'?'bad':'')));
$('mutebtn').textContent=s.muted==='1'?'Unmute':'Mute';
const rows=[['Node',s.node||'-'],['Detail',s.status||'-'],['Receiving',s.rx==='1'?'yes':'no'],['Transmitting',s.tx==='1'?'yes':'no'],['Round trip',s.rtt+' ms'],['Jitter',s.jitterMs+' ms, buffer '+s.jitterFrames+'/'+s.jitterTarget+' frames, late '+s.late+', concealed '+s.concealed],['Voice frames',s.voiceRx+' in, '+s.voiceTx+' out, '+s.retrans+' retransmits'],['Wi-Fi',s.ip+' ('+s.rssi+' dBm)'],['Registration',s.reg],['Hardware','board '+s.board+', DAC '+s.dac+', mic ADC '+s.adc+', touch '+s.touch],['Memory',s.heap+' B heap, '+s.psram+' B PSRAM'],['Uptime / version',s.uptime+' s, v'+s.version+' built '+s.built]];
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
// Link map: this device -> the node we called (hub) -> every node the hub reports as linked. Entries are mode letter + node:
// T transceive, R receive only (monitor), C connecting.
// Callsign lookups. The listing site answers a burst with HTTP 429, so ask one node at a time, back off when told to, and keep
// answers (also "unknown node") in localStorage so a reload does not ask again.
let NI={};try{NI=JSON.parse(localStorage.getItem('wsNI')||'{}')}catch(x){}
const NQ=[];let nbusy=false,nwait=0;
function nodeName(n){if(NI[n]!==undefined||NQ.includes(n))return;NQ.push(n);nrun()}
async function nrun(){if(nbusy)return;nbusy=true;
while(NQ.length){const n=NQ[0];if(Date.now()<nwait){await new Promise(r=>setTimeout(r,nwait-Date.now()));continue}
try{const r=await fetch('https://stats.allstarlink.org/api/stats/'+n);
if(r.status===429){nwait=Date.now()+8000;continue}
NQ.shift();if(r.ok){const j=(await r.json()).node||{};NI[n]=String(j.callsign||'').trim()}else if(r.status===404)NI[n]='';
try{localStorage.setItem('wsNI',JSON.stringify(NI))}catch(x){}}
catch(x){NQ.shift();nwait=Date.now()+3000}   // network error: skip this node for now, it is asked again on the next map draw
await new Promise(r=>setTimeout(r,600))}
nbusy=false}
const DOTS=[];
function drawMap(s){const svg=$('map'),note=$('mapnote');
if(s.link!=='Connected'){drawMap.last='';svg.style.display='none';note.textContent='Connect to a node to see the nodes linked to it.';return}
const L=(s.links||'').split(',').filter(x=>/^[A-Za-z]\d+$/.test(x.trim())).map(x=>({m:x.trim()[0].toUpperCase(),n:x.trim().slice(1)}));
const seen=new Set(),ls=L.filter(e=>e.n!==s.node&&!seen.has(e.n)&&seen.add(e.n));
note.textContent=ls.length?ls.length+' node'+(ls.length>1?'s':'')+' linked to '+s.node+'. Solid teal: transceive (audio both ways). Solid amber: receive only (monitor). Dotted grey: still connecting.':'No link list received from '+s.node+' yet (it is sent every few seconds, and only by nodes that have other links).';
ls.forEach(e=>nodeName(e.n));nodeName(s.node);
const sig=s.node+'|'+ls.map(e=>e.m+e.n+(NI[e.n]||'')).join()+(NI[s.node]||'');if(sig===drawMap.last)return;drawMap.last=sig;   // redrawing would drop a hover tooltip
const cx=450,cy=280,col={T:'#2dd4bf',R:'#f59e0b',C:'#8896a8'},N=ls.length,two=N>24,sm=N>16;let h='',d='';DOTS.length=0;
// The callsign (node number until it is known) is printed outward along the line from the hub; every node, inner ring included
const lab=(x,y,cx,cy,n)=>{const a=Math.atan2(y-cy,x-cx),L=Math.cos(a)<0,deg=a*180/Math.PI+(L?180:0),t=esc(NI[n]||n);return `<text transform="translate(${x},${y}) rotate(${deg}) translate(${L?-13:13},0)" text-anchor="${L?'end':'start'}" dominant-baseline="central" fill="#ffffff" font-size="${sm?10:12}">${t}</text>`};
ls.forEach((e,i)=>{const a=2*Math.PI*i/N-Math.PI/2,k=two&&i%2?0.62:1,x=cx+Math.cos(a)*330*k,y=cy+Math.sin(a)*190*k,c=col[e.m]||col.C,tip=e.n+(NI[e.n]?'  '+NI[e.n]:'')+'  ('+({T:'transceive',R:'receive only',C:'connecting'}[e.m]||e.m)+')';
h+=`<line pointer-events="none" x1="${cx}" y1="${cy}" x2="${x}" y2="${y}" stroke="${c}" stroke-width="${sm?1.5:2}" ${e.m==='C'?'stroke-dasharray="5 4"':''} opacity=".7"/>`;
DOTS.push([x,y,tip]);d+=`<g><circle cx="${x}" cy="${y}" r="${sm?6:9}" fill="#0a0e13" stroke="${c}" stroke-width="2.5"/><circle cx="${x}" cy="${y}" r="14" fill="transparent"/>`+lab(x,y,cx,cy,e.n)+'</g>'});h+=d;   // dots after all the lines, so no line sits over a dot and blocks its hover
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
build();$('c_authMode').onchange=sync;load();favLoad();poll();setInterval(poll,1500);
</script></body></html>)HTML";
