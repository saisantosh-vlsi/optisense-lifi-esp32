// OptiSense AI + Li-Fi  PRO  (ESP32 DevKit V1)
// BH1750: SDA=GPIO21, SCL=GPIO22
// Li-Fi TX: GPIO18 -> R1 -> BC548B -> red LED      (HIGH = LED on)
// Li-Fi RX: GPIO19 <- LM358 pin 7                  (HIGH = light seen)
// Phone: join Wi-Fi "OptiSense" (password optisense123), open http://192.168.4.1

#include <Wire.h>
#include <BH1750.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include "driver/gpio.h"

#define SDA_PIN 21
#define SCL_PIN 22
#define TX_PIN  18
#define RX_PIN  19

#define MAXLEN 32          // max message length
#define MAXE 640           // max recorded edges per frame
#define MIN_EDGE_US 80     // edges closer than this are glitches
#define SYNC 0xD3          // sync byte after the preamble

const char* AP_SSID = "OptiSense";
const char* AP_PASS = "optisense123";   // at least 8 characters

BH1750 lightMeter(0x23);
WebServer server(80);
bool bhOk = false;

// ---------- lux ----------
float lbuf[5] = {0, 0, 0, 0, 0};
int lbi = 0;
float lux = 0;
uint32_t lastLux = 0;

// ---------- Li-Fi state ----------
uint32_t bitUs = 2000;                 // 2000 us per bit = 500 bps
volatile uint32_t edgeT[MAXE];
volatile uint8_t  edgeL[MAXE];
volatile int      edgeN = 0;
volatile uint32_t lastEdgeUs = 0;
uint32_t eT[MAXE];
uint8_t  eL[MAXE];

char txMsg[MAXLEN + 1] = "";
char lastSent[MAXLEN + 1] = "";
char rxText[MAXLEN + 1] = "";
volatile bool txPending = false;
volatile int  linkBusy = 0;
bool tuneOn = false;
uint32_t framesSent = 0, rxOk = 0, crcErr = 0, rseq = 0;
int rok = 0;

// ---------- OTA ----------
uint32_t otaUntil = 0;
bool otaOk = false;

// ---------- web page ----------
const char PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="en" data-theme="dark"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#0a0f1e"><title>OptiSense AI</title>
<style>
:root{--bg:#0a0f1e;--card:rgba(255,255,255,.06);--bd:rgba(255,255,255,.13);--tx:#e8ecff;--mut:#8f9ac0;--acc:#4fd1c5;--acc2:#7c5cff;--ok:#3ddc97;--bad:#ff5d73;--warn:#ffc857}
[data-theme=light]{--bg:#eef2fb;--card:rgba(255,255,255,.85);--bd:rgba(20,30,70,.14);--tx:#141b34;--mut:#5b6690}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;font:15px/1.4 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;color:var(--tx);background:var(--bg);min-height:100vh;padding-bottom:86px}
body:before{content:"";position:fixed;left:0;right:0;top:0;bottom:0;z-index:-1;background:radial-gradient(900px 500px at 15% -10%,rgba(124,92,255,.28),transparent),radial-gradient(700px 500px at 100% 10%,rgba(79,209,197,.2),transparent)}
.top{position:sticky;top:0;z-index:5;display:flex;justify-content:space-between;align-items:center;padding:10px 14px;background:var(--card);border-bottom:1px solid var(--bd);-webkit-backdrop-filter:blur(12px);backdrop-filter:blur(12px)}
.logo{display:flex;align-items:center;gap:8px;line-height:1.1}.logo b{font-size:17px}.logo span{color:var(--mut);font-size:12px}
.chips{display:flex;gap:6px;flex-wrap:wrap;justify-content:flex-end}
.chip{display:inline-block;padding:3px 9px;border-radius:99px;font-size:11px;border:1px solid var(--bd);background:var(--card);color:var(--mut)}
.chip.ok{color:var(--ok);border-color:var(--ok)}.chip.bad{color:var(--bad);border-color:var(--bad)}.chip.warn{color:var(--warn);border-color:var(--warn)}
.wrap{max-width:560px;margin:0 auto;padding:0 12px}
.tab{display:none}.tab.on{display:block;animation:in .25s ease}
@keyframes in{from{opacity:0;transform:translateY(6px)}to{opacity:1;transform:none}}
.card{background:var(--card);border:1px solid var(--bd);border-radius:18px;padding:14px;margin:12px 0;-webkit-backdrop-filter:blur(10px);backdrop-filter:blur(10px);box-shadow:0 8px 30px rgba(0,0,0,.18)}
.card h3{margin:0 0 8px;font-size:12px;letter-spacing:.09em;text-transform:uppercase;color:var(--mut);font-weight:600}
.grid{display:grid;grid-template-columns:repeat(2,1fr);gap:8px}.g3{grid-template-columns:repeat(3,1fr)}.g4{grid-template-columns:repeat(4,1fr)}
.tile{background:rgba(127,127,160,.13);border-radius:12px;padding:8px 4px;text-align:center}
.tile b{display:block;font-size:18px}.tile small{color:var(--mut);font-size:11px}
.btn{border:0;border-radius:12px;padding:10px 14px;font-weight:700;font-size:14px;color:#04121a;background:linear-gradient(135deg,var(--acc),var(--acc2));cursor:pointer}
.btn.ghost{background:transparent;color:var(--tx);border:1px solid var(--bd);font-weight:500}.btn.red{background:var(--bad);color:#fff}.btn.sm{padding:6px 10px;font-size:12px}.btn:active{transform:scale(.97)}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin:6px 0}
input,select{background:rgba(127,127,160,.13);border:1px solid var(--bd);color:var(--tx);border-radius:10px;padding:9px;font-size:14px;min-width:0;width:100%}
.f{flex:1;min-width:90px}.f label{display:block;font-size:11px;color:var(--mut);margin-bottom:2px}
.s{color:var(--mut);font-size:12px}
.gauge{position:relative;width:240px;max-width:100%;margin:0 auto}.gauge svg{width:100%;display:block}
.gc{position:absolute;left:0;right:0;top:0;bottom:0;display:flex;flex-direction:column;align-items:center;justify-content:center}
#lux{font-size:46px;font-weight:700;line-height:1}
#gfg{transition:stroke-dasharray .5s ease}
canvas{width:100%;height:170px;display:block}
.log{max-height:260px;overflow:auto;display:flex;flex-direction:column;gap:6px}
.bb{max-width:82%;padding:6px 11px;border-radius:14px;font-size:14px;word-break:break-word}
.bb small{display:block;font-size:10px;opacity:.7}
.bb.tx{align-self:flex-end;background:linear-gradient(135deg,var(--acc),var(--acc2));color:#04121a}
.bb.rx{align-self:flex-start;background:rgba(127,127,160,.25)}.bb.er{align-self:flex-start;background:rgba(255,93,115,.2);color:var(--bad)}
.seg{display:flex;border:1px solid var(--bd);border-radius:12px;overflow:hidden}
.seg button{flex:1;padding:8px 0;border:0;background:transparent;color:var(--mut);font-size:13px}.seg button.on{background:var(--acc);color:#04121a;font-weight:700}
.dot{width:12px;height:12px;border-radius:50%;background:#556;display:inline-block;vertical-align:middle}
.dot.on{background:var(--ok);box-shadow:0 0 12px var(--ok);animation:pu 1s infinite}@keyframes pu{50%{opacity:.5}}
.pb{height:8px;background:rgba(127,127,160,.22);border-radius:99px;overflow:hidden}.pb div{height:100%;width:0;background:linear-gradient(90deg,var(--acc),var(--acc2));transition:width .25s}
table{width:100%;border-collapse:collapse;font-size:13px}td,th{padding:4px 6px;text-align:left;border-bottom:1px solid var(--bd)}th{color:var(--mut);font-weight:600}
.res{font-size:14px;line-height:1.7;margin-top:6px}.res b{color:var(--acc)}
.kv{display:flex;justify-content:space-between;padding:5px 0;border-bottom:1px solid var(--bd);font-size:14px}.kv span{color:var(--mut)}
.sw{display:flex;gap:10px}.sw i{width:28px;height:28px;border-radius:50%;border:2px solid var(--bd);cursor:pointer}
nav{position:fixed;left:0;right:0;bottom:0;display:flex;background:var(--card);-webkit-backdrop-filter:blur(14px);backdrop-filter:blur(14px);border-top:1px solid var(--bd);padding-bottom:env(safe-area-inset-bottom);z-index:9}
nav button{flex:1;border:0;background:transparent;color:var(--mut);padding:8px 0 6px;font-size:11px}
nav button i{display:block;font-style:normal;font-size:21px;line-height:1.2}nav button.on{color:var(--acc)}
#toast{position:fixed;left:50%;bottom:92px;transform:translate(-50%,20px);background:rgba(0,0,0,.8);color:#fff;padding:8px 14px;border-radius:99px;opacity:0;transition:.25s;z-index:20;font-size:13px;pointer-events:none}
#toast.show{opacity:1;transform:translate(-50%,0)}
@media (prefers-reduced-motion:reduce){*{animation:none!important;transition:none!important}}
</style></head><body>

<header class="top"><div class="logo">
<svg width="28" height="28" viewBox="0 0 24 24"><circle cx="12" cy="12" r="4.5" fill="var(--acc)"/><g stroke="var(--acc2)" stroke-width="2" stroke-linecap="round"><path d="M12 2v3M12 19v3M2 12h3M19 12h3M5 5l2 2M17 17l2 2M19 5l-2 2M7 17l-2 2"/></g></svg>
<div><b>OptiSense</b><br><span>AI + Li-Fi</span></div></div>
<div class="chips"><span class="chip" id="cBh">sensor</span><span class="chip" id="cCl">0 clients</span></div></header>

<main class="wrap">

<section class="tab on" id="t0">
<div class="card" style="text-align:center">
<div class="gauge"><svg viewBox="0 0 200 200"><defs><linearGradient id="gg" x1="0" y1="1" x2="1" y2="0"><stop offset="0" stop-color="#7c5cff"/><stop offset=".5" stop-color="#4fd1c5"/><stop offset="1" stop-color="#ffc857"/></linearGradient></defs>
<circle cx="100" cy="100" r="80" fill="none" stroke="rgba(127,127,160,.22)" stroke-width="14" stroke-linecap="round" stroke-dasharray="377 503" transform="rotate(135 100 100)"/>
<circle id="gfg" cx="100" cy="100" r="80" fill="none" stroke="url(#gg)" stroke-width="14" stroke-linecap="round" stroke-dasharray="0 503" transform="rotate(135 100 100)"/></svg>
<div class="gc"><div id="lux">--</div><div class="s">lux</div><span class="chip" id="lab">-</span></div></div>
<div class="s" id="trend">&nbsp;</div></div>
<div class="grid g4"><div class="tile"><b id="mn">-</b><small>Min</small></div><div class="tile"><b id="mx">-</b><small>Max</small></div><div class="tile"><b id="av">-</b><small>Average</small></div><div class="tile"><b id="ct">0</b><small>Samples</small></div></div>
<div class="card"><h3>Live light curve</h3><canvas id="c0"></canvas>
<div class="row"><button class="btn sm" id="pb" onclick="pause()">Pause</button><button class="btn sm ghost" onclick="resetStats()">Reset</button><button class="btn sm ghost" onclick="csvLux()">Export CSV</button></div></div>
</section>

<section class="tab" id="t1">
<div class="card"><h3>Link status</h3>
<div class="row" style="justify-content:space-between"><span><span class="dot" id="rxd"></span> Receiver sees light: <b id="rx">-</b></span><span class="chip" id="st">idle</span></div>
<canvas id="c1" style="height:50px"></canvas>
<div class="grid g3" style="margin-top:8px"><div class="tile"><b id="fs">0</b><small>Sent</small></div><div class="tile"><b id="ok">0</b><small>Received</small></div><div class="tile"><b id="crc">0</b><small>CRC errors</small></div></div>
<div class="row" style="justify-content:space-between"><span class="s">Link quality</span><b id="lq">-</b></div><div class="pb"><div id="lqb"></div></div></div>
<div class="card"><h3>Transmit</h3>
<div class="row"><input id="msg" maxlength="32" placeholder="message (max 32 characters)" oninput="est()" style="flex:1"><button class="btn" onclick="send()">Send</button></div>
<div class="row"><button class="btn sm ghost" onclick="q(this)">HELLO</button><button class="btn sm ghost" onclick="q(this)">OptiSense</button><button class="btn sm ghost" onclick="q(this)">LiFi OK</button><button class="btn sm ghost" onclick="q(this)">12345</button></div>
<div class="s" id="est">&nbsp;</div>
<div class="s" style="margin-top:8px">Bit rate</div>
<div class="seg" id="seg"><button data-b="250" onclick="setRate(250)">250</button><button data-b="500" onclick="setRate(500)">500</button><button data-b="1000" onclick="setRate(1000)">1000</button><button data-b="2000" onclick="setRate(2000)">2000</button></div>
<div class="row"><button class="btn ghost" id="tb" onclick="tune()">LED on (tune)</button></div></div>
<div class="card"><h3>Messages</h3><div class="log" id="log"></div></div>
</section>

<section class="tab" id="t2">
<div class="card"><h3>Grating setup</h3>
<div class="row"><div class="f"><label>Grating</label><select id="gr" onchange="grSel()"><option value="1600">CD (1600 nm)</option><option value="740">DVD (740 nm)</option><option value="3333">300 lines/mm</option><option value="1667">600 lines/mm</option><option value="1000">1000 lines/mm</option><option value="">Custom</option></select></div>
<div class="f"><label>d (nm)</label><input id="d" type="number" step="any" value="1600"></div></div>
<div class="row"><div class="f"><label>L: grating to screen (cm)</label><input id="L" type="number" step="any" value="20"></div>
<div class="f"><label>Centre position (mm)</label><input id="cen" type="number" step="any" value="0"></div></div>
<div class="row"><div class="f"><label>Ambient lux</label><input id="amb" type="number" step="any" value="0"></div>
<div class="f"><label>Known wavelength (nm, optional)</label><input id="kn" type="number" step="any"></div></div></div>
<div class="card"><h3>Scan</h3>
<div class="row"><input id="pos" type="number" step="any" placeholder="sensor position (mm)" style="flex:1"><button class="btn" onclick="recScan()">Record</button></div>
<canvas id="c2"></canvas>
<div class="row"><button class="btn" onclick="calcScan()">Find peak and wavelength</button><button class="btn sm ghost" onclick="clrScan()">Clear</button><button class="btn sm ghost" onclick="csvScan()">CSV</button></div>
<div class="res" id="sres"></div><table id="stab"></table></div>
</section>

<section class="tab" id="t3">
<div class="card"><h3>Inverse-square law</h3>
<div class="row"><div class="f"><label>Distance (cm)</label><input id="idist" type="number" step="any"></div><div class="f"><label>Ambient lux</label><input id="iamb" type="number" step="any" value="0"></div></div>
<div class="row"><button class="btn" onclick="recInv()">Record lux now</button><button class="btn sm ghost" onclick="clrInv()">Clear</button></div>
<canvas id="c3"></canvas><div class="res" id="ires"></div><table id="itab"></table></div>
<div class="card"><h3>Absorption (Beer-Lambert)</h3>
<div class="row"><button class="btn ghost" onclick="setRef()">1. Reference (no filter)</button><button class="btn" onclick="setSmp()">2. With filter</button></div>
<div class="res" id="ares">Measure the reference first, then place the filter.</div></div>
</section>

<section class="tab" id="t4">
<div class="card"><h3>Device</h3>
<div class="kv"><span>Chip</span><b id="sChip">-</b></div><div class="kv"><span>CPU / Flash</span><b id="sCpu">-</b></div><div class="kv"><span>SDK</span><b id="sSdk">-</b></div>
<div class="kv"><span>Wi-Fi network</span><b id="sSsid">-</b></div><div class="kv"><span>Clients</span><b id="sCl">-</b></div>
<div class="kv"><span>Uptime</span><b id="sUp">-</b></div><div class="kv"><span>Free memory</span><b id="sHeap">-</b></div></div>
<div class="card"><h3>Firmware update (OTA)</h3>
<div class="kv"><span>Upload window</span><b id="otas">closed</b></div>
<div class="row"><button class="btn" onclick="otaOn()">Enable for 5 minutes</button></div>
<div class="row"><input type="file" id="fw" accept=".bin"></div>
<div class="pb"><div id="pg"></div></div>
<div class="row"><button class="btn" onclick="upload()">Upload firmware</button></div><div class="res" id="ures"></div></div>
<div class="card"><h3>Appearance</h3>
<div class="row"><button class="btn ghost" onclick="theme()">Dark / light</button><div class="sw" id="sw"></div></div>
<div class="row"><button class="btn red" onclick="reboot()">Reboot device</button></div></div>
</section>

</main>

<nav>
<button class="on" onclick="tab(0)"><i>&#9728;</i>Lux</button>
<button onclick="tab(1)"><i>&#128225;</i>Li-Fi</button>
<button onclick="tab(2)"><i>&#127752;</i>Scan</button>
<button onclick="tab(3)"><i>&#129514;</i>Lab</button>
<button onclick="tab(4)"><i>&#9881;</i>System</button>
</nav>
<div id="toast"></div>

<script>
var $=function(id){return document.getElementById(id);};
var store={get:function(k,d){try{var v=localStorage.getItem(k);return v===null?d:v;}catch(e){return d;}},set:function(k,v){try{localStorage.setItem(k,v);}catch(e){}}};
var D=null,busy=false,paused=false,lx=[],hist=[],mn=1e9,mx=-1,sm=0,ct=0,rxh=[],seq=0,seqInit=false;
var scan=[],peakX=null,inv=[],invFit=null,ref=null,cur=0;
var ACC=[['#4fd1c5','#7c5cff'],['#ffc857','#ff5d73'],['#3ddc97','#2f9bff'],['#ff7ad9','#7c5cff']];

function now(){return new Date().toTimeString().slice(0,8);}
function fmt(v){return v>=1000?(v/1000).toFixed(1)+'k':v>=100?String(Math.round(v)):v.toFixed(1);}
function lab(v){return v<10?'Dark':v<100?'Dim':v<1000?'Indoor':v<10000?'Bright':'Sunlight';}
function css(n){return getComputedStyle(document.documentElement).getPropertyValue(n).trim();}
function toast(t){var e=$('toast');e.textContent=t;e.classList.add('show');clearTimeout(toast.t);toast.t=setTimeout(function(){e.classList.remove('show');},2200);}
function fmtUp(s){var h=Math.floor(s/3600),m=Math.floor(s%3600/60),x=s%60;return h+':'+('0'+m).slice(-2)+':'+('0'+x).slice(-2);}

function tab(n){cur=n;for(var i=0;i<5;i++){$('t'+i).classList.toggle('on',i==n);}
 var b=document.querySelectorAll('nav button');for(var j=0;j<b.length;j++){b[j].classList.toggle('on',j==n);}
 window.scrollTo(0,0);redraw();if(n==4)info();}
function redraw(){if(cur==0)line($('c0'),lx,null);if(cur==1)strip();if(cur==2)drawScan();if(cur==3)drawInv();}
window.onresize=redraw;

function setup(cv){var r=window.devicePixelRatio||1,w=cv.clientWidth,h=cv.clientHeight;
 if(cv.width!=Math.round(w*r)||cv.height!=Math.round(h*r)){cv.width=Math.round(w*r);cv.height=Math.round(h*r);}
 var g=cv.getContext('2d');g.setTransform(r,0,0,r,0,0);g.clearRect(0,0,w,h);return {g:g,w:w,h:h};}

function line(cv,ys,xs,o){var c=setup(cv),g=c.g,w=c.w,h=c.h;if(w<10||!ys.length)return null;o=o||{};
 var L=36,R=8,T=8,B=20,pw=w-L-R,ph=h-T-B;
 var x0=xs?Math.min.apply(null,xs):0,x1=xs?Math.max.apply(null,xs):Math.max(ys.length-1,1);
 var y1=Math.max(10,Math.max.apply(null,ys))*1.1;
 var X=function(v){return L+(x1==x0?pw/2:(v-x0)/(x1-x0)*pw);},Y=function(v){return T+ph-v/y1*ph;};
 g.lineWidth=1;g.font='10px sans-serif';
 for(var i=0;i<=4;i++){var yy=T+ph*i/4;g.strokeStyle=css('--bd');g.beginPath();g.moveTo(L,yy);g.lineTo(w-R,yy);g.stroke();g.fillStyle=css('--mut');g.fillText(fmt(y1*(1-i/4)),2,yy+3);}
 if(xs){g.fillStyle=css('--mut');g.textAlign='left';g.fillText(fmt(x0),L,h-5);g.textAlign='right';g.fillText(fmt(x1),w-R,h-5);g.textAlign='left';}
 var P=ys.map(function(v,i){return [X(xs?xs[i]:i),Y(v)];});
 var gr=g.createLinearGradient(0,T,0,T+ph);gr.addColorStop(0,css('--acc')+'55');gr.addColorStop(1,css('--acc')+'00');
 g.beginPath();P.forEach(function(p,i){if(i)g.lineTo(p[0],p[1]);else g.moveTo(p[0],p[1]);});
 g.strokeStyle=css('--acc');g.lineWidth=2;g.lineJoin='round';g.stroke();
 g.lineTo(P[P.length-1][0],T+ph);g.lineTo(P[0][0],T+ph);g.closePath();g.fillStyle=gr;g.fill();
 if(o.dots){g.fillStyle=css('--warn');P.forEach(function(p){g.beginPath();g.arc(p[0],p[1],3,0,6.3);g.fill();});}
 return {X:X,Y:Y,T:T,ph:ph};}

function strip(){var c=setup($('c1')),g=c.g;if(c.w<10||!rxh.length)return;var dx=c.w/59,py=0;
 g.strokeStyle=css('--ok');g.lineWidth=2;g.beginPath();
 rxh.forEach(function(v,i){var x=i*dx,y=v?8:c.h-8;if(i){g.lineTo(x,py);g.lineTo(x,y);}else g.moveTo(x,y);py=y;});g.stroke();}

function gauge(v){var f=Math.max(0,Math.min(1,Math.log(v+1)/Math.LN10/5));$('gfg').setAttribute('stroke-dasharray',(f*377).toFixed(1)+' 503');}
function trend(){var n=lx.length;if(n<6)return;var a=(lx[n-1]+lx[n-2]+lx[n-3])/3,b=(lx[n-4]+lx[n-5]+lx[n-6])/3,r=b>0?(a-b)/b:0;
 $('trend').textContent=r>0.05?'\u25B2 rising':r<-0.05?'\u25BC falling':'\u25A0 steady';}
function pause(){paused=!paused;$('pb').textContent=paused?'Resume':'Pause';}
function resetStats(){lx=[];hist=[];mn=1e9;mx=-1;sm=0;ct=0;}
function csv(name,rows){var b=new Blob([rows.join('\n')],{type:'text/csv'});var a=document.createElement('a');a.href=URL.createObjectURL(b);a.download=name;document.body.appendChild(a);a.click();setTimeout(function(){URL.revokeObjectURL(a.href);a.remove();},500);}
function csvLux(){if(!hist.length){toast('No data yet');return;}csv('optisense_lux.csv',['time,lux'].concat(hist.map(function(h){return h[0]+','+h[1].toFixed(2);})));}

function show(){var d=D;
 $('cBh').className='chip '+(d.bh?'ok':'bad');$('cBh').textContent=d.bh?'BH1750 online':'BH1750 missing';
 $('cCl').textContent=d.cl+(d.cl==1?' client':' clients');
 $('lux').textContent=d.lux<100?d.lux.toFixed(1):String(Math.round(d.lux));
 $('lab').textContent=lab(d.lux);gauge(d.lux);
 if(!paused){lx.push(d.lux);if(lx.length>120)lx.shift();hist.push([now(),d.lux]);if(hist.length>3000)hist.shift();
  mn=Math.min(mn,d.lux);mx=Math.max(mx,d.lux);sm+=d.lux;ct++;
  $('mn').textContent=fmt(mn);$('mx').textContent=fmt(mx);$('av').textContent=fmt(sm/ct);$('ct').textContent=ct;
  if(cur==0)line($('c0'),lx,null);trend();}
 $('rxd').className='dot'+(d.rx?' on':'');$('rx').textContent=d.rx?'YES':'no';
 rxh.push(d.rx);if(rxh.length>60)rxh.shift();if(cur==1)strip();
 $('st').textContent=d.tune?'LED tuning':d.st?'sending':'idle';$('st').className='chip'+(d.tune?' warn':d.st?' ok':'');
 $('fs').textContent=d.fs;$('ok').textContent=d.ok;$('crc').textContent=d.crc;
 var tot=d.ok+d.crc,q=tot?Math.round(d.ok/tot*100):null;
 $('lq').textContent=q===null?'-':q+'%';$('lqb').style.width=(q===null?0:q)+'%';
 var sb=document.querySelectorAll('#seg button');for(var i=0;i<sb.length;i++){sb[i].classList.toggle('on',parseInt(sb[i].getAttribute('data-b'))==d.bps);}
 $('tb').textContent=d.tune?'LED off (stop tuning)':'LED on (tune)';
 if(!seqInit){seq=d.rseq;seqInit=true;}else if(d.rseq!=seq){seq=d.rseq;bubble(d.rok?'rx':'er',d.rok?d.rtxt:'Corrupted frame (CRC error)');}
 $('sUp').textContent=fmtUp(d.up);$('sHeap').textContent=Math.round(d.heap/1024)+' KB';$('sCl').textContent=d.cl;
 $('otas').textContent=d.ota>0?'open '+Math.floor(d.ota/60)+':'+('0'+d.ota%60).slice(-2):'closed';}

async function tick(){if(busy)return;busy=true;try{var r=await fetch('/data');D=await r.json();show();}catch(e){$('lab').textContent='offline';}busy=false;}
setInterval(tick,500);tick();

function bubble(k,t){var l=$('log'),e=document.createElement('div');e.className='bb '+k;e.appendChild(document.createTextNode(t));
 var s=document.createElement('small');s.textContent=(k=='tx'?'sent ':k=='rx'?'received ':'')+now();e.appendChild(s);l.appendChild(e);
 while(l.children.length>60)l.removeChild(l.firstChild);l.scrollTop=l.scrollHeight;}
function est(){var n=$('msg').value.length;if(!n){$('est').innerHTML='&nbsp;';return;}var bits=34+8*n;$('est').textContent='about '+(bits/(D?D.bps:500)).toFixed(1)+' s on air ('+bits+' bits)';}
function q(b){$('msg').value=b.textContent;est();}
async function send(){var m=$('msg').value.trim();if(!m)return;if(D&&D.tune){toast('Stop tuning first');return;}
 try{var r=await fetch('/send?m='+encodeURIComponent(m));var t=await r.text();
  if(t=='ok'){bubble('tx',m);$('msg').value='';est();}else toast('Not sent: '+t);}catch(e){toast('Send failed');}}
function tune(){var on=!(D&&D.tune);fetch('/tune?on='+(on?1:0));toast(on?'LED on':'LED off');}
function setRate(b){fetch('/rate?bps='+b);toast(b+' bps');}

function grSel(){var v=$('gr').value;if(v)$('d').value=v;}
function recScan(){var x=parseFloat($('pos').value);if(isNaN(x)||!D)return;var a=parseFloat($('amb').value)||0;
 scan.push({x:x,l:Math.max(0,D.lux-a)});scan.sort(function(p,q2){return p.x-q2.x;});peakX=null;renderScan();drawScan();$('pos').value='';$('pos').focus();}
function delS(i){scan.splice(i,1);peakX=null;renderScan();drawScan();}
function clrScan(){scan=[];peakX=null;renderScan();drawScan();$('sres').innerHTML='';}
function renderScan(){var h='<tr><th>mm</th><th>lux</th><th></th></tr>';
 scan.forEach(function(p,i){h+='<tr><td>'+p.x+'</td><td>'+p.l.toFixed(1)+'</td><td><a href="#" onclick="delS('+i+');return false">&#10005;</a></td></tr>';});$('stab').innerHTML=scan.length?h:'';}
function drawScan(){var cv=$('c2');if(!scan.length){setup(cv);return;}
 var s=line(cv,scan.map(function(p){return p.l;}),scan.map(function(p){return p.x;}),{dots:1});
 if(s&&peakX!==null){var g=cv.getContext('2d');g.strokeStyle=css('--warn');g.lineWidth=1.5;g.setLineDash([4,4]);g.beginPath();g.moveTo(s.X(peakX),s.T);g.lineTo(s.X(peakX),s.T+s.ph);g.stroke();g.setLineDash([]);}}
function calcScan(){if(scan.length<3){$('sres').textContent='Record at least 3 points';return;}
 var k=0;scan.forEach(function(p,i){if(p.l>scan[k].l)k=i;});var px=scan[k].x;
 if(k>0&&k<scan.length-1){var a=scan[k-1],b=scan[k],c=scan[k+1],den=(a.x-b.x)*(a.x-c.x)*(b.x-c.x);
  if(den!==0){var A=(c.x*(b.l-a.l)+b.x*(a.l-c.l)+a.x*(c.l-b.l))/den,B=(c.x*c.x*(a.l-b.l)+b.x*b.x*(c.l-a.l)+a.x*a.x*(b.l-c.l))/den;
   if(A<0){var v=-B/(2*A);if(v>=a.x&&v<=c.x)px=v;}}}
 peakX=px;var cen=parseFloat($('cen').value)||0,L=parseFloat($('L').value)*10,dd=parseFloat($('d').value),kn=parseFloat($('kn').value);
 var y=Math.abs(px-cen),th=Math.atan(y/L),lam=dd*Math.sin(th);
 var h='Peak at <b>'+px.toFixed(1)+' mm</b><br>y = '+y.toFixed(1)+' mm, &theta; = '+(th*180/Math.PI).toFixed(2)+'&deg;<br>Wavelength &asymp; <b>'+lam.toFixed(0)+' nm</b>';
 if(kn>0)h+='<br>Error vs '+kn+' nm: <b>'+((lam-kn)/kn*100).toFixed(1)+'%</b>';
 $('sres').innerHTML=h;drawScan();}
function csvScan(){if(!scan.length){toast('No points');return;}csv('optisense_scan.csv',['position_mm,lux'].concat(scan.map(function(p){return p.x+','+p.l.toFixed(2);})));}

function recInv(){var dist=parseFloat($('idist').value);if(!(dist>0)||!D)return;var a=parseFloat($('iamb').value)||0;
 inv.push({d:dist,l:Math.max(0.01,D.lux-a)});inv.sort(function(p,q2){return p.d-q2.d;});$('idist').value='';calcInv();}
function delI(i){inv.splice(i,1);calcInv();}
function clrInv(){inv=[];invFit=null;calcInv();}
function calcInv(){var h='<tr><th>cm</th><th>lux</th><th>lux&middot;d&sup2;</th><th></th></tr>';
 inv.forEach(function(p,i){h+='<tr><td>'+p.d+'</td><td>'+p.l.toFixed(1)+'</td><td>'+(p.l*p.d*p.d).toFixed(0)+'</td><td><a href="#" onclick="delI('+i+');return false">&#10005;</a></td></tr>';});
 $('itab').innerHTML=inv.length?h:'';
 if(inv.length<3){invFit=null;$('ires').textContent=inv.length?'Record at least 3 distances':'';drawInv();return;}
 var n=inv.length,sx=0,sy=0,sxx=0,sxy=0,ks=0;
 inv.forEach(function(p){var x=Math.log(p.d),y=Math.log(p.l);sx+=x;sy+=y;sxx+=x*x;sxy+=x*y;ks+=p.l*p.d*p.d;});
 var den=n*sxx-sx*sx;if(den==0)return;var sl=(n*sxy-sx*sy)/den,ic=(sy-sl*sx)/n;invFit={n:-sl,A:Math.exp(ic)};
 var ok=Math.abs(-sl-2)<0.25;
 $('ires').innerHTML='Exponent n = <b>'+(-sl).toFixed(2)+'</b><br>Mean lux&middot;d&sup2; = <b>'+(ks/n).toFixed(0)+'</b><br>'+(ok?'<span style="color:var(--ok)">Inverse-square law holds</span>':'<span style="color:var(--warn)">Deviates from n = 2 (check source size and stray light)</span>');
 drawInv();}
function drawInv(){var cv=$('c3');if(!inv.length){setup(cv);return;}
 var s=line(cv,inv.map(function(p){return p.l;}),inv.map(function(p){return p.d;}),{dots:1});
 if(s&&invFit){var g=cv.getContext('2d'),d0=inv[0].d,d1=inv[inv.length-1].d;g.strokeStyle=css('--warn');g.lineWidth=1.5;g.setLineDash([4,4]);g.beginPath();
  for(var i=0;i<=30;i++){var dd=d0+(d1-d0)*i/30,v=invFit.A*Math.pow(dd,-invFit.n),X=s.X(dd),Y=s.Y(v);if(i)g.lineTo(X,Y);else g.moveTo(X,Y);}
  g.stroke();g.setLineDash([]);}}
function setRef(){if(!D)return;ref=D.lux;$('ares').innerHTML='Reference: <b>'+ref.toFixed(1)+' lux</b>. Now place the filter and press step 2.';}
function setSmp(){if(!D||ref===null||ref<=0){toast('Set the reference first');return;}var T=D.lux/ref;
 $('ares').innerHTML='Reference '+ref.toFixed(1)+' lux<br>With filter '+D.lux.toFixed(1)+' lux<br>Transmittance T = <b>'+(T*100).toFixed(1)+'%</b><br>Absorbance A = <b>'+(T>0?(-Math.log(T)/Math.LN10).toFixed(3):'high')+'</b>';}

async function info(){try{var r=await fetch('/info');var i=await r.json();$('sChip').textContent=i.chip+' rev '+i.rev;$('sCpu').textContent=i.cpu+' MHz / '+Math.round(i.flash/1048576)+' MB';$('sSdk').textContent=i.sdk;$('sSsid').textContent=i.ssid;}catch(e){}}
function otaOn(){fetch('/ota/on').then(function(){toast('OTA open for 5 minutes');});}
function upload(){var f=$('fw').files[0];if(!f){toast('Choose a .bin file');return;}if(!D||!D.ota){toast('Enable OTA first');return;}
 var x=new XMLHttpRequest(),fd=new FormData();fd.append('update',f);
 x.upload.onprogress=function(e){if(e.lengthComputable)$('pg').style.width=(e.loaded/e.total*100)+'%';};
 x.onload=function(){$('ures').textContent=x.responseText;toast(x.responseText);};
 x.onerror=function(){$('ures').textContent='Connection lost (the device may be rebooting)';};
 x.open('POST','/update');x.send(fd);}
function reboot(){if(confirm('Reboot the device?'))fetch('/reboot');}
function theme(){var t=document.documentElement.getAttribute('data-theme')=='dark'?'light':'dark';document.documentElement.setAttribute('data-theme',t);store.set('th',t);redraw();}
function setAcc(i){document.documentElement.style.setProperty('--acc',ACC[i][0]);document.documentElement.style.setProperty('--acc2',ACC[i][1]);store.set('acc',i);redraw();}
document.documentElement.setAttribute('data-theme',store.get('th','dark'));
$('sw').innerHTML=ACC.map(function(a,i){return '<i style="background:linear-gradient(135deg,'+a[0]+','+a[1]+')" onclick="setAcc('+i+')"></i>';}).join('');
setAcc(parseInt(store.get('acc',0))||0);
</script></body></html>
)rawliteral";

// ---------- Li-Fi helpers ----------
uint8_t crc8(const uint8_t* d, int n) {
  uint8_t c = 0;
  for (int i = 0; i < n; i++) {
    c ^= d[i];
    for (int b = 0; b < 8; b++) c = (c & 0x80) ? (uint8_t)((c << 1) ^ 0x07) : (uint8_t)(c << 1);
  }
  return c;
}

void IRAM_ATTR onEdge() {                    // records every change on RX_PIN
  uint32_t now = micros();
  int lvl = gpio_get_level((gpio_num_t)RX_PIN);
  if (edgeN > 0 && (now - lastEdgeUs) < MIN_EDGE_US) {   // glitch: drop the pair
    edgeN--;
    lastEdgeUs = (edgeN > 0) ? edgeT[edgeN - 1] : now;
    return;
  }
  if (edgeN < MAXE) { edgeT[edgeN] = now; edgeL[edgeN] = lvl; edgeN++; }
  lastEdgeUs = now;
}

void sendBit(int b, uint32_t &t) {
  digitalWrite(TX_PIN, b);
  t += bitUs;
  while ((int32_t)(micros() - t) < 0) { }
}
void sendByte(uint8_t v, uint32_t &t) {
  for (int i = 7; i >= 0; i--) sendBit((v >> i) & 1, t);
}

void doTx() {                                // frame: preamble, sync, len, data, crc8
  int len = strlen(txMsg);
  uint8_t pk[MAXLEN + 2];
  pk[0] = len;
  memcpy(pk + 1, txMsg, len);
  uint8_t crc = crc8(pk, len + 1);
  noInterrupts(); edgeN = 0; interrupts();
  linkBusy = 1;
  uint32_t t = micros();
  for (int i = 0; i < 10; i++) sendBit(i % 2 == 0 ? 1 : 0, t);
  sendByte(SYNC, t);
  for (int i = 0; i < len + 1; i++) sendByte(pk[i], t);
  sendByte(crc, t);
  digitalWrite(TX_PIN, LOW);
  strcpy(lastSent, txMsg);
  framesSent++;
  txPending = false;
  linkBusy = 0;
}

int decodeFrame() {                          // 0 = noise, 1 = ok, 2 = CRC/format error
  noInterrupts();
  int n = edgeN; if (n > MAXE) n = MAXE;
  for (int i = 0; i < n; i++) { eT[i] = edgeT[i]; eL[i] = edgeL[i]; }
  edgeN = 0;
  interrupts();
  if (n < 6) return 0;
  int s = 0;
  while (s < n && eL[s] != 1) s++;
  if (s >= n) return 0;
  uint32_t t0 = eT[s];
  auto bitAt = [&](int k) -> int {
    uint32_t ts = t0 + (uint32_t)k * bitUs + bitUs / 2;
    int lvl = 0;
    for (int i = 0; i < n; i++) { if ((int32_t)(eT[i] - ts) <= 0) lvl = eL[i]; else break; }
    return lvl;
  };
  auto byteAt = [&](int sb) -> int {
    int v = 0;
    for (int i = 0; i < 8; i++) v = (v << 1) | bitAt(sb + i);
    return v;
  };
  for (int k = 0; k < 10; k++) if (bitAt(k) != (k % 2 == 0 ? 1 : 0)) return 0;
  if (byteAt(10) != SYNC) return 0;
  int len = byteAt(18);
  if (len < 1 || len > MAXLEN) return 2;
  uint8_t pk[MAXLEN + 2];
  pk[0] = len;
  for (int i = 0; i < len; i++) pk[1 + i] = byteAt(26 + 8 * i);
  int crcRx = byteAt(26 + 8 * len);
  if (crc8(pk, len + 1) != crcRx) return 2;
  for (int i = 0; i < len; i++) {
    char c = (char)pk[1 + i];
    if (c < 32 || c > 126 || c == '"' || c == '\\') c = '?';   // keep the JSON safe
    rxText[i] = c;
  }
  rxText[len] = 0;
  return 1;
}

void checkRx() {
  if (edgeN > 0 && (uint32_t)(micros() - lastEdgeUs) > 40 * bitUs) {
    int r = decodeFrame();
    if (r == 1) { rxOk++; rseq++; rok = 1; }
    else if (r == 2) { crcErr++; rseq++; rok = 0; rxText[0] = 0; }
  }
}

// ---------- web handlers ----------
void handleRoot() { server.send_P(200, "text/html", PAGE); }

void handleData() {
  char j[560];
  int32_t otaRem = (int32_t)(otaUntil - millis());
  int otaSec = (otaRem > 0) ? (int)(otaRem / 1000) : 0;
  snprintf(j, sizeof(j),
    "{\"lux\":%.1f,\"bh\":%d,\"rx\":%d,\"tune\":%d,\"st\":%d,\"bps\":%lu,\"sent\":\"%s\",\"rtxt\":\"%s\","
    "\"rseq\":%lu,\"rok\":%d,\"fs\":%lu,\"ok\":%lu,\"crc\":%lu,\"up\":%lu,\"heap\":%lu,\"ota\":%d,\"cl\":%d}",
    lux, bhOk ? 1 : 0, digitalRead(RX_PIN), tuneOn ? 1 : 0, (int)linkBusy,
    (unsigned long)(1000000UL / bitUs), lastSent, rxText, (unsigned long)rseq, rok,
    (unsigned long)framesSent, (unsigned long)rxOk, (unsigned long)crcErr,
    (unsigned long)(millis() / 1000), (unsigned long)ESP.getFreeHeap(), otaSec,
    (int)WiFi.softAPgetStationNum());
  server.send(200, "application/json", j);
}

void handleInfo() {
  char j[300];
  snprintf(j, sizeof(j),
    "{\"chip\":\"%s\",\"rev\":%d,\"cpu\":%d,\"flash\":%lu,\"sdk\":\"%s\",\"ssid\":\"%s\"}",
    ESP.getChipModel(), (int)ESP.getChipRevision(), (int)ESP.getCpuFreqMHz(),
    (unsigned long)ESP.getFlashChipSize(), ESP.getSdkVersion(), AP_SSID);
  server.send(200, "application/json", j);
}

void handleSend() {
  if (txPending || tuneOn) { server.send(200, "text/plain", "busy"); return; }
  String m = server.arg("m");
  int n = 0;
  for (size_t i = 0; i < m.length() && n < MAXLEN; i++) {
    char c = m[i];
    if (c >= 32 && c <= 126 && c != '"' && c != '\\') txMsg[n++] = c;
  }
  txMsg[n] = 0;
  if (n == 0) { server.send(200, "text/plain", "empty"); return; }
  txPending = true;
  server.send(200, "text/plain", "ok");
}

void handleTune() {
  tuneOn = (server.arg("on") == "1");
  digitalWrite(TX_PIN, tuneOn ? HIGH : LOW);
  server.send(200, "text/plain", "ok");
}

void handleRate() {
  int bps = server.arg("bps").toInt();
  if (bps == 250 || bps == 500 || bps == 1000 || bps == 2000) bitUs = 1000000UL / bps;
  server.send(200, "text/plain", "ok");
}

void handleUpdateDone() {
  if (!otaOk) { server.send(403, "text/plain", "OTA is off. Enable it first."); return; }
  bool ok = !Update.hasError();
  server.send(200, "text/plain", ok ? "Update OK, rebooting..." : "Update FAILED");
  if (ok) { delay(500); ESP.restart(); }
}

void handleUpload() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    otaOk = ((int32_t)(otaUntil - millis()) > 0);
    if (otaOk) Update.begin(UPDATE_SIZE_UNKNOWN);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (otaOk) Update.write(up.buf, up.currentSize);
  } else if (up.status == UPLOAD_FILE_END) {
    if (otaOk) Update.end(true);
  }
}

// ---------- setup and loop ----------
void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN);
  bhOk = lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE);
  if (!bhOk) Serial.println("BH1750 not found - check wiring");

  pinMode(TX_PIN, OUTPUT);
  digitalWrite(TX_PIN, LOW);
  pinMode(RX_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(RX_PIN), onEdge, CHANGE);

  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.print("Open http://");
  Serial.println(WiFi.softAPIP());

  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.on("/info", handleInfo);
  server.on("/send", handleSend);
  server.on("/tune", handleTune);
  server.on("/rate", handleRate);
  server.on("/ota/on", []() { otaUntil = millis() + 300000UL; server.send(200, "text/plain", "ok"); });
  server.on("/reboot", []() { server.send(200, "text/plain", "rebooting"); delay(300); ESP.restart(); });
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpload);
  server.begin();
}

void loop() {
  server.handleClient();

  if (millis() - lastLux >= 250) {           // lux, averaged over 5 readings
    lastLux = millis();
    float v = lightMeter.readLightLevel();
    if (v >= 0) {
      lbuf[lbi] = v;
      lbi = (lbi + 1) % 5;
      float s = 0;
      for (int i = 0; i < 5; i++) s += lbuf[i];
      lux = s / 5.0;
    }
  }

  if (txPending && !tuneOn) doTx();          // blocking: about 0.2 to 1.2 s per message
  checkRx();
  delay(1);
}
