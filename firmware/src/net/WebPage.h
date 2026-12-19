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
#msg{margin-left:10px;font-size:13px}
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

<div class="card"><h2>Diagnostics</h2><div class="row" style="margin-bottom:12px">
<button onclick="cmd('loopback')">Mic &rarr; speaker test</button><button onclick="cmd('reboot')">Restart</button>
<button onclick="if(confirm('Forget the Wi-Fi network and open the setup portal?'))cmd('forgetwifi')">Forget Wi-Fi</button></div>
<pre id="log"></pre></div></main>
<script>
const F={station:[['callsign','Callsign','text'],['node','Your node number','text','The AllStarLink node number this device calls from. Standard IAX2 only'],['nodePassword','Node password','secret','Only needed to register with allstarlink.org']],
calls:[['authMode','Connection type','sel',['Standard IAX2 (your own node)','Web Transceiver (AllStarLink portal login)']],['aslUser','Portal callsign (Web Transceiver)','text','Your allstarlink.org login. Not the node settings below'],['aslPass','Portal password (Web Transceiver)','secret','Your allstarlink.org website password'],['iaxUser','IAX user','text','Standard IAX2 only. "radio" for most public nodes'],['iaxSecret','IAX secret','secret','Standard IAX2 only. Leave blank if the node does not ask for one'],['hubHost','Fixed server (optional)','text','host or host:port. Calls this server for every node instead of looking the node up'],['defaultNode','Default node','text','Used by Redial on the device'],['dirDomain','Directory domain','text'],['allowPlaintext','Accept plaintext authentication','bool','Sends the secret unencrypted. Only if the node offers nothing else'],['registerAsl','Register with allstarlink.org','bool','Makes this node number point to this device']],
audio:[['volume','Speaker volume (0-100)','num'],['micGain','Microphone gain (0-100)','num'],['micChannel','Microphone','sel',['MIC1','MIC2','Both']],['pttLatch','Latching talk button','bool','Tap to talk, tap to stop'],['keyBeeps','Key beeps','bool'],['txTimeoutS','Transmit time-out (s, 0 = off)','num'],['jitterMin','Receive buffer min (x20 ms)','num'],['jitterMax','Receive buffer max (x20 ms)','num']],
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
function sync(){const wt=$('c_authMode').value==='1';for(const k of['node','nodePassword','iaxUser','iaxSecret','allowPlaintext']){$('c_'+k).disabled=wt;const x=$('x_'+k);if(x)x.disabled=wt;$('c_'+k).closest('div').style.opacity=wt?.4:1}}
async function save(ev){ev.preventDefault();let b='';for(const g in F)for(const[k,,t]of F[g]){const e=$('c_'+k);
if(t==='bool')b+=k+'='+(e.checked?1:0)+'\n';else{b+=k+'='+e.value.replace(/\n/g,' ')+'\n';if(t==='secret'&&$('x_'+k).checked)b+=k+'_clear=1\n'}}
const r=await fetch('/api/config',{method:'POST',body:b});const m=$('msg');m.textContent=r.ok?'Saved':await r.text();m.style.color=r.ok?'#22c55e':'#f08a8a';if(r.ok)load();return false}
async function cmd(n,a){const r=await fetch('/api/cmd',{method:'POST',body:'name='+n+'&arg='+encodeURIComponent(a||'')});if(!r.ok)alert(await r.text())}
async function poll(){try{const s=kv(await(await fetch('/api/status')).text());const L=$('link');L.textContent=s.link;L.className='pill '+(s.link==='Connected'?'on':(/Calling|Looking|Signing/.test(s.link)?'busy':(s.link==='Call failed'?'bad':'')));
$('mutebtn').textContent=s.muted==='1'?'Unmute':'Mute';
const rows=[['Node',s.node||'-'],['Detail',s.status||'-'],['Receiving',s.rx==='1'?'yes':'no'],['Transmitting',s.tx==='1'?'yes':'no'],['Round trip',s.rtt+' ms'],['Jitter',s.jitterMs+' ms, buffer '+s.jitterFrames+'/'+s.jitterTarget+' frames, late '+s.late+', concealed '+s.concealed],['Voice frames',s.voiceRx+' in, '+s.voiceTx+' out, '+s.retrans+' retransmits'],['Wi-Fi',s.ip+' ('+s.rssi+' dBm)'],['Registration',s.reg],['Hardware','board '+s.board+', DAC '+s.dac+', mic ADC '+s.adc+', touch '+s.touch],['Memory',s.heap+' B heap, '+s.psram+' B PSRAM'],['Uptime / version',s.uptime+' s, v'+s.version]];
$('stat').innerHTML=rows.map(r=>`<span>${r[0]}</span><span>${r[1]}</span>`).join('');$('log').textContent=await(await fetch('/api/log')).text()}catch(e){}}
build();$('c_authMode').onchange=sync;load();poll();setInterval(poll,1500);
</script></body></html>)HTML";
