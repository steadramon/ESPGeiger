/*
  CounterWeb.cpp - Counter HTTP routes (/json, /clicks, /hist, /pause, ...)

  Request-cold code, kept out of the counting TU (icache)

  Copyright (C) 2023 @steadramon

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/
#include "App/MeasureIds.h"
#if M_HAS_COUNTER
#include <Arduino.h>
#include <EGHttpServer.h>
#include <EGJson.h>
#include "Counter.h"
#include "Corium/Console/Console.h"
#include "App/AppKeys.h"
#include "App/ExternalPause.h"
#include "App/MeasureIds.h"
#include "Corium/Measure/Measure.h"
#include "Corium/Prefs/Prefs.h"
#include "Corium/Util/StringUtil.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/Util/Words.h"
#include "Corium/System/Clock.h"
#include "Corium/System/Uptime.h"
#include "Corium/WebPortal/WebPortal.h"
#include "Corium/Platform/Chip.h"
#include "HIST_JS.gz.h"
#include "JS_BUNDLE.gz.h"
#if CORIUM_HAS_TIMER1 && defined(EG_TIMER1) && defined(EG_TIMER1_STATS)
#include <EGTimer1.h>
#endif

namespace CounterRoutes { void registerRoutes(EGHttpServer& http); }

extern const char statusJS[]    PROGMEM;
#if CORIUM_HAS_FEW_SOCKETS
extern const char picographJS[] PROGMEM;
#endif

static void clicks_day(EGHttpResponse& res) {
  corium::WebPortal::sendf(res, PSTR("{\"last_day\":[%d"), (int)gcounter.clicks_hour);

  const int n = gcounter.day_hourly_history.size();
  for (int i = n; i > 0; i--) {
    corium::WebPortal::sendf(res, PSTR(",%d"), (int)gcounter.day_hourly_history[i - 1]);
  }

  corium::WebPortal::sendf(res,
    PSTR("],\"today\":%d,\"yesterday\":%d,\"ratio\":\"%s\""),
    (int)gcounter.clicks_today,
    (int)gcounter.clicks_yesterday,
    corium::Prefs::getString("counter", EG_K_RATIO));
}

static void clicks_since(EGHttpResponse& res) {
  if (corium::Clock::synced) {
    char start[24];
    fmtU64(start, sizeof(start), (uint64_t)corium::Clock::bootEpoch);
    corium::WebPortal::sendf(res, PSTR(",\"start\":%s"), start);
  } else {
    corium::WebPortal::sendf(res,
      PSTR(",\"uptime\":%lu"), (unsigned long)corium::Uptime::since(corium::Uptime::start));
  }
}

static void clicks_life(EGHttpResponse& res) {
  char clk[24];
  fmtU64(clk, sizeof(clk), gcounter.get_lifetime_clicks_total());
  corium::WebPortal::sendf(res,
    PSTR(",\"life\":{\"clk\":%s,\"fbt\":%lu,\"secs\":%lu}"),
    clk, (unsigned long)gcounter.get_first_boot_ts(),
    gcounter.get_lifetime_seconds());
}

// log2 buckets, 64 us to 512 s+
static void clicks_hist(EGHttpResponse& res) {
  const uint8_t nb = Counter::pulse_histogram_buckets();
  uint32_t hist[nb];
  gcounter.pulse_histogram(hist);
  corium::WebPortal::sendf(res, PSTR(",\"hist\":[%lu"), (unsigned long)hist[0]);
  for (uint8_t b = 1; b < nb; b++) {
    corium::WebPortal::sendf(res, PSTR(",%lu"), (unsigned long)hist[b]);
  }
  res.sendChunk(F("]"));
  uint32_t min_us = gcounter.get_min_pulse_us();
  if (min_us > 0) {
    corium::WebPortal::sendf(res, PSTR(",\"min_pulse_us\":%lu"), (unsigned long)min_us);
  }
}

static void hClicks(EGHttpRequest& req, EGHttpResponse& res, void*) {
  res.beginChunked(200, FPSTR(HTTP_CT_JSON));
  clicks_day(res);
  gcounter.input()->appendClicksExtra(res);
  clicks_since(res);
  if (gcounter.get_lifetime_enabled()) clicks_life(res);
  clicks_hist(res);
  res.sendChunk(F("}"));
  res.endChunked();
}

static void hLastData(EGHttpRequest& req, EGHttpResponse& res, void*) {
  // GeigerLog field order, keep it
  // CPM,CPS,CPM1st,CPS1st,CPM2nd,CPS2nd,CPM3rd,CPS3rd,Temp,Press,Humid,Xtra
  char cpm[16], cps[16], cpm5[16], cpm15[16], t[16], h[16], p[16], xtra[16];
  corium::m_text(K_M_CPM,   corium::M_OUT_JSON, cpm,   sizeof(cpm));
  corium::m_text(K_M_CPS,   corium::M_OUT_JSON, cps,   sizeof(cps));
  corium::m_text(K_M_CPM5,  corium::M_OUT_JSON, cpm5,  sizeof(cpm5));
  corium::m_text(K_M_CPM15, corium::M_OUT_JSON, cpm15, sizeof(cpm15));
  corium::m_text(M_T,       corium::M_OUT_JSON, t,     sizeof(t));
  corium::m_text(M_H,       corium::M_OUT_JSON, h,     sizeof(h));
  corium::m_text(M_P,       corium::M_OUT_JSON, p,     sizeof(p));
  if (!M_HAS_HV || !corium::m_text(M_HV, corium::M_OUT_JSON, xtra, sizeof(xtra)))
    corium::m_text(K_M_USV, corium::M_OUT_JSON, xtra, sizeof(xtra));

  char out[8 * sizeof(cpm) + 32];   // 8 fields and the commas
  snprintf_P(out, sizeof(out),
    PSTR("%s, %s, %s, , %s, , , , %s, %s, %s, %s"),
    cpm, cps, cpm5, cpm15, t, p, h, xtra);
  res.send(200, FPSTR(HTTP_CT_PLAIN), out);
}

#if GEIGER_IS_TEST(GEIGER_TYPE)
// Up to 2 dp, a bad value leaves the target as it was
static void set_target(const char* s) {
  int32_t target;
  if (parseCenti(s, &target) && target > 0) gcounter.set_target_cpm(target / 100.0f);
}

static void hSetCPM(EGHttpRequest& req, EGHttpResponse& res, void*) {
  set_target(req.arg(F("v")));
  res.send(200, FPSTR(HTTP_CT_PLAIN), FPSTR(W_OK_TEXT));
}

static void cmd_target() { set_target(corium::Console::next()); }
CORIUM_REGISTER_CMD(target, cmd_target)
#endif

#if CORIUM_HAS_TIMER1 && defined(EG_TIMER1) && defined(EG_TIMER1_STATS)
// diag only, not a measurement
static void json_timer1_stats(EGHttpResponse& res) {
  char buf[200];
  int n;
  for (uint8_t i = 0; (n = EGTimer1::stats_json(buf, sizeof(buf), i)) > 0; i++) {
    if ((size_t)n < sizeof(buf)) res.sendChunk(buf, (size_t)n);
  }
}
#endif

static void send_part(void* arg, const char* s, size_t n) {
  static_cast<EGHttpResponse*>(arg)->sendChunk(s, n);
}

static void hJson(EGHttpRequest& req, EGHttpResponse& res, void*) {
  bool raw = req.arg(F("raw")) != nullptr;
  res.beginChunked(200, FPSTR(HTTP_CT_JSON));
  char out[256];
  EGJson j(out, sizeof(out), send_part, &res);
  j.map_begin();
  corium::m_json_display(j, raw);
  j.flush();   // closed by hand
#if CORIUM_HAS_TIMER1 && defined(EG_TIMER1) && defined(EG_TIMER1_STATS)
  if (raw) json_timer1_stats(res);
#endif
  res.sendChunk(F("}"));
  res.endChunked();
}

static const char HISTORY_BODY_LIFETIME[] PROGMEM = R"HTML(
<div id=lf style=display:none><h2>Lifetime</h2><div class=card><div id=g2>
<div><span class=muted>Clicks </span><b id=lfc>&mdash;</b></div>
<div><span class=muted>Dose </span><b id=lfs class=dose>&mdash;</b></div>
<div><span class=muted>Tracked </span><b id=lfd>&mdash;</b></div>
<div><span class=muted>Install age </span><b id=lfi>&mdash;</b></div>
<div><span class=muted>Avg CPM </span><b id=lfa>&mdash;</b></div>
</div><p style="margin:.8em 0 0"><button class=danger onclick="if(confirm('Reset lifetime counters?'))fetch('/life/reset',{method:'POST'}).then(r=>r.ok?location.reload():r.text().then(alert))">Reset lifetime</button></p></div></div>
)HTML";

static const char HISTORY_BODY_INTERPULSE[] PROGMEM = R"HTML(
<h2>Inter-pulse intervals</h2>
<div class=card style="margin:.4em 0">
<div id=ph class=bar-row></div>
<div id=phL class=bar-lbls></div>
<div class=muted style="font-size:.85em;margin-top:.4em">log<sub>2</sub> buckets 64&micro;s to &ge;512s &middot; cumulative since boot<span id=mpW style=display:none> &middot; observed min <b id=mp>&mdash;</b></span></div>
</div>
)HTML";

static const char HISTORY_BODY_LAST24[] PROGMEM = R"HTML(
<h2>Last 24 hours</h2>
<div class=card style="margin:.4em 0"><div id=g2>
<div><span class=muted>Today </span><b id=hsT>&mdash;</b></div>
<div><span class=muted>Yesterday </span><b id=hsY>&mdash;</b></div>
<div><span class=muted id=hsAL>24h avg CPM </span><b id=hsA>&mdash;</b></div>
<div><span class=muted>24h peak CPM </span><b id=hsP>&mdash;</b></div>
<div><span class=muted>Day rate vs yesterday </span><b id=hsD>&mdash;</b></div>
</div></div>
<div id=bc class="bar-row bot"></div>
<table>
<thead><tr><th>Date</th><th>Clicks</th><th>Avg CPM</th><th><span class=usvL>&micro;Sv</span></th></tr></thead>
<tbody id=tb></tbody>
</table>
<script src=/histjs)HTML" CORIUM_CACHE_BUST R"HTML(></script>
)HTML";

static const char HIST_JS[] PROGMEM = R"JS(
fetch('/clicks').then(r=>r.json()).then(o=>{
  var $=byID,N=Date.now()/1000|0,T=o.today||0,Y=o.yesterday||0,
      tb=$('tb'),
      start=new Date(o.start*1000),
      rlv='roll' in o?o.roll*1000:3600000,
      rows='',mx=0,sum=0,
      F=s=>s>=31536000?(s/31536000).toFixed(1)+'y':s>=86400?(s/86400|0)+'d':s>=3600?(s/3600).toFixed(1)+'h':s>=60?(s/60|0)+'m':s+'s';
  if('life' in o){
    var L=o.life,ts=L.secs>0?L.secs:(L.fbt>0?N-L.fbt:0);
    $('lfc').textContent=L.clk.toLocaleString();
    setDose($('lfs'),L.clk/60/o.ratio);
    if(ts>0){$('lfd').textContent=F(ts);$('lfa').textContent=(L.clk*60/ts).toFixed(1)}
    if(L.fbt>0)$('lfi').textContent=F(N-L.fbt);
    $('lf').style.display='';
  }
  if(!('start' in o))$('hsT').innerHTML='<a href=/network#time>Clock not set</a>';else{
  var nowMs=Date.now(),curB=Math.floor(nowMs/rlv)*rlv,pk=0,bs=o.start*1000;
  o.last_day.forEach((n,i)=>{
    sum+=n;if(n>mx)mx=n;
    var sd=curB-i*rlv,ed=i?sd+rlv:nowMs;
    if(i===o.last_day.length-1&&sd<bs)sd=bs;
    var ms=ed-sd;
    if(ms>0){var r=n*60000/ms;if(r>pk)pk=r}
  });
  $('hsT').textContent=T.toLocaleString();
  $('hsY').textContent=Y.toLocaleString();
  var es=Math.max(0,N-o.start),
      h60=rlv>=3600000&&es>=3600&&bs<=curB-rlv,
      cpmA=h60?((o.last_day[1]||0)*(60-new Date().getUTCMinutes())/60+(o.last_day[0]||0))/60
              :es>0?sum*60/Math.min(es,86400):0,
      M=N%86400,
      ok=Y>0&&M>=3600&&o.start<=N-M-86400,
      Tp=M>0?T*86400/M:T,
      p=ok?(Tp-Y)*100/Y:0;
  $('hsA').textContent=Math.round(cpmA);
  $('hsAL').textContent=(h60?'1h ':'')+'avg CPM ';
  $('hsP').textContent=Math.round(pk);
  $('hsD').textContent=ok?(p>=0?'+':'')+p.toFixed(1)+'%':'—';
  if(mx<1)mx=1;
  var bars='';
  for(var i=23;i>=0;i--){
    var v=o.last_day[i]||0,
        h=v?(v/mx*100).toFixed(1)+'%':'3px',
        bg=v?'var(--accent)':'var(--border)';
    bars+='<div class=bar-cell style="background:'+bg+';height:'+h+';min-height:3px" title="'+v+'"></div>';
  }
  byID('bc').innerHTML=bars;
  o.last_day.forEach(function(n,idx){
    var off=idx*rlv,
        sd=new Date(Math.floor(Date.now()/rlv)*rlv-off),
        ed=new Date(sd.getTime()+rlv);
    if(idx==0)ed=new Date();
    if(idx==o.last_day.length-1&&sd<start)sd=start;
    var mins=(ed-sd)/60000,
        ok=mins>0&&o.ratio>0,
        uv=ok?n/mins/o.ratio:0;
    rows+='<tr><td>'+sd.toLocaleString()+'</td><td>'+n+'</td><td>'+(ok?Math.ceil(n/mins):'—')+'</td><td'+(ok?' class=usv data-uv="'+uv+'"':'')+'>'+(ok?uv.toFixed(4):'—')+'</td></tr>';
  });
  tb.innerHTML=rows;
  }
  if(o.hist&&o.hist.length&&$('ph')){
    var H=o.hist,mh=1,
        L=['<64us','<128us','<256us','<512us','<1ms','<2ms','<4ms','<8ms','<16ms','<32ms','<64ms','<128ms','<256ms','<512ms','<1s','<2s','<4s','<8s','<16s','<32s','<1m','<2m','<4m','<8m','>8m'],
        showL=[0,4,8,12,16,20,24];
    H.forEach(v=>{if(v>mh)mh=v});
    var hb='',lb='';
    for(var i=0;i<H.length;i++){
      var v=H[i],hp=v?(v/mh*100).toFixed(1)+'%':'2px',
          bg=v?'var(--accent)':'var(--border)',
          ta=i===0?'left':i===H.length-1?'right':'center';
      hb+='<div class=bar-cell style="background:'+bg+';height:'+hp+';min-height:2px" title="'+L[i]+': '+v+'"></div>';
      lb+='<div class=bar-cell style="text-align:'+ta+'">'+(showL.indexOf(i)>=0?L[i]:'')+'</div>';
    }
    $('ph').innerHTML=hb;
    $('phL').innerHTML=lb;
  }
  if(o.min_pulse_us&&$('mp')){
    var u=o.min_pulse_us,
        s=u<1000?u+'µs':u<1e6?(u/1000).toFixed(u<10000?2:1)+'ms':(u/1e6).toFixed(2)+'s';
    $('mp').textContent=s;
    $('mpW').style.display='';
  }
  if(window.applyRad)applyRad();
});
)JS";

static void hHistory(EGHttpRequest& req, EGHttpResponse& res, void*) {
  corium::WebPortal::beginPage(res, F("History"), corium::DeviceInfo::displayName());
  res.sendChunk(FPSTR(HISTORY_BODY_LIFETIME));
#if !GEIGER_IS_UDPRX(GEIGER_TYPE) || defined(CORIUM_LINUX_STATION)
  // Udp rx comes in batches, so there are no real intervals
#ifdef CORIUM_LINUX_STATION
  if (gcounter.chosen() == GEIGER_IN_GPIO)
#endif
  res.sendChunk(FPSTR(HISTORY_BODY_INTERPULSE));
#endif
  res.sendChunk(FPSTR(HISTORY_BODY_LAST24));
  corium::WebPortal::endPage(res);
}

static void hHistJs(EGHttpRequest& req, EGHttpResponse& res, void*) {
#if EG_GZ_HIST_JS
  corium::WebPortal::sendGz(res, FPSTR(HTTP_CT_JS), HIST_JS_GZ, HIST_JS_GZ_LEN);
#else
  res.addHeader(FPSTR(HTTP_H_CACHE), FPSTR(HTTP_CACHE_FOREVER));
  res.send(200, FPSTR(HTTP_CT_JS), FPSTR(HIST_JS));
#endif
}

static void hLifeReset(EGHttpRequest& req, EGHttpResponse& res, void*) {
  if (!gcounter.reset_lifetime()) {
    res.send(500, FPSTR(HTTP_CT_PLAIN), F("Not saved"));
    return;
  }
  res.send(200, FPSTR(HTTP_CT_PLAIN), FPSTR(W_OK_TEXT));
}

// /pause?s=N, 0 resumes, max 24 h
static void hPause(EGHttpRequest& req, EGHttpResponse& res, void*) {
  const char* sec = req.arg(F("s"));
  if (sec && !ExternalPause::start_s(sec)) {
    res.send(400, FPSTR(HTTP_CT_PLAIN), F("s is seconds, 0 resumes"));
    return;
  }
  char body[40];
  uint32_t rem = ExternalPause::remaining_s();
  snprintf_P(body, sizeof(body),
             rem ? PSTR("PAUSED %u s") : PSTR("RESUMED"), (unsigned)rem);
  res.send(200, FPSTR(HTTP_CT_PLAIN), body);
}

// JS for /status, it polls /json and /cs
#if !EG_GZ_JS_BUNDLE
extern const char cmdJS[] PROGMEM = R"JS(function cmdSend(e){e.preventDefault();var i=byID('ci'),v=i.value.trim();if(!v)return!1;var h=2166136261;for(var k=0;k<v.length;k++)h=Math.imul(h^v.charCodeAt(k),16777619)>>>0;if(h==1532375204)byID('snd').click();else if(h==4098154876)toggleCrt();else{fetch('/webcmd',{method:'POST',body:v});if(window._boost)_boost()}i.value='';return!1})JS";

extern const char statusJS[] PROGMEM = R"JS(
!function(){var $=byID,B=$('blip'),U=$('upt'),C=$('cpm'),T=$('tc'),V=$('usv'),S=$('cs'),R=$('rssi'),W=$('tw'),D=Date,O=setTimeout,P=n=>String(n).padStart(2,"0"),e=new Graph("g1",["CPM","CPM5","CPM15"],"cpm","g2",5,null,0,!0,!0,5,15);e.av=3;
if(W&&window.GPIN>=0)W.innerHTML+=' (GPIO '+window.GPIN+')';
if(window.BO)$('bw').style.display='';
var ac,cps=0,nb,mu=$('snd'),mt=1,AC=window.AudioContext||window.webkitAudioContext;
var LS=localStorage;
function applySnd(){var s=LS.sndBtn,c=document.documentElement.classList.contains('crt');mu.style.display=(s==='1'||(c&&s!=='0'))?'':'none'}
applySnd();window.applySnd=applySnd;
function ensureAC(){if(!mt&&!ac&&AC){ac=new AC();var N=Math.floor(ac.sampleRate*.008);nb=ac.createBuffer(1,N,ac.sampleRate);var d=nb.getChannelData(0),sd=2166136261>>>0,cid=window.CHIPID||'0';for(var i=0;i<cid.length;i++)sd=Math.imul(sd^cid.charCodeAt(i),16777619)>>>0;if(!sd)sd=1;for(var i=0;i<N;i++){sd^=sd<<13;sd^=sd>>>17;sd^=sd<<5;d[i]=((sd&65535)/32768-1)*Math.exp(-i*.04)}}if(ac&&ac.resume)ac.resume()}
mu.onclick=function(){mt=!mt;mu.textContent='Sound: '+(mt?'off':'on');ensureAC()};
window.toggleTick=()=>{LS.sndBtn=LS.sndBtn==='1'?'0':'1';applySnd()};
(function clk(){var n=500;
if(cps>0&&!mt&&ac){
var t=ac.currentTime,s=ac.createBufferSource(),f=ac.createBiquadFilter(),g=ac.createGain();
s.buffer=nb;f.type='bandpass';f.frequency.value=1200;f.Q.value=2;g.gain.value=1.1;
s.connect(f);f.connect(g);g.connect(ac.destination);s.start(t);
n=Math.max(20,-Math.log(1-Math.random())/cps*1000)}
O(clk,n)})();
if(window._seedHist&&window._seedHist.length){var N=window._seedHist.length,w=D.now();window._seedHist.forEach((v,i)=>e.update([v,v,v],new D(w-(N-1-i)*1e3).toLocaleTimeString()))}
var I=2e3,K='#0c9',A=0,F=function(){B.classList.add('f');O(()=>B.classList.remove('f'),90)};
B.style.setProperty('--blip',K);
setInterval(function(){A+=100/I;if(A>=1){F();if((A-=1)>3)A=3}},100);
var Q=function(){if(!window._csk){window._csk=1;csK(100)}};
live("/json",1e3,function(s){Q();var o=s==null?0:JSON.parse(s),k=o?o.alert?2:o.warn?1:0:3,L=$('al');
if(L.k!=k){L.k=k;L.style.display=k?'':'none';L.className='a '+(k==2?'ae':'aw');L.innerHTML=k>2?'<b>&#9888; Not updating</b> - no reply from the device.':'&#9888; '+(k>1?'Alert':'Warning')+' level reached'}
if(!o){cps=0;I=Infinity}else{var u=o.ut;
U.textContent=(u/86400|0)+"d "+P((u/3600|0)%24)+":"+P((u/60|0)%60)+":"+P(u%60);
var dd=o.c-o.c5,a5=o.c<10&&o.c5<10&&dd*dd<9*o.c5,dc=a5?o.c5:o.c;C.textContent=dc.toFixed(2)+(a5?" (5m avg)":"");T.textContent=o.tc;setUsv(V,dc/o.r);S.textContent=o.cs.toFixed(2);cps=o.cs;
var v=o.rssi,p=v<=-100?0:v>=-50?100:2*(v+100);R.textContent=v?v+' dBm ('+p+'%)':'-';
if(W)W.style.display=/silent/.test(o.health)||o.tube===0?'':'none';
if(o.t!=null||o.h!=null||o.p!=null){var tu=o.tu|0,us=['\xb0C','\xb0F','K'],ps=[];if(o.t!=null)ps.push(['Temp',o.t.toFixed(1)+us[tu]]);if(o.h!=null)ps.push(['Humid',o.h.toFixed(0)+'%']);if(o.p!=null)ps.push(['Press',o.p.toFixed(1)+' hPa']);var fx=ps.length>2;$('envR').className=fx?'row envflex':'row';$('envR').innerHTML=ps.map(fx?function(p){return '<div><b>'+p[0]+'</b>'+p[1]+'</div>'}:function(p){return '<b>'+p[0]+'</b><span>'+p[1]+'</span>'}).join('');$('envR').style.display=''}else $('envR').style.display='none';
e.update([o.c,o.c5,o.c15]);var r=o.c5>0&&o.c>0?o.c/o.c5:1;
I=Math.max(334,Math.min(4e3,2e3/r));
var z=(o.c-o.c5)/Math.sqrt(Math.max(o.c5,1e-6));
K=o.c<.01&&o.c5<.01?'#5be':z>3?'#d50':z>1.5?'#e90':z<-1.5?'#c7a':'#0c9';
B.style.setProperty('--blip',K)}},250)}();
var DD=Date,lc=0,id=0,M=1e4,dl=200,dz=0,T1,ci=3e3;
var csK=live(function(){if(lc&&DD.now()-lc>1.08e7)id=0;return"/cs?c1="+id},3e3,function(n){lc=DD.now();if(n==null)return;T1=T1||byID("t1");
var nl=n.indexOf("\n"),ab=(T1.scrollHeight-T1.scrollTop-T1.clientHeight)<50,h=n.substr(0,nl).split(",");
id=h[0];dz=+h[1]||0;var e=n.substr(nl+1);
if(e){e=e.replace(/(^|\(x\d+ to )(\d\d):(\d\d):(\d\d)(?!\*)/gm,function(_,p,h,m,s){
var b=-new DD().getTimezoneOffset(),T=((+h*60+(+m)+b-dz)%1440+1440)%1440;
return p+String(T/60|0).padStart(2,"0")+":"+String(T%60).padStart(2,"0")+":"+s});
var L=T1.value.split("\n"),f=e.split("\n"),R=/^(\d\d:\d\d:\d\d[ *])(.*?)(?: \(x(\d+) to ([^)]*)\))?$/,a=R.exec(L[L.length-2]),b=R.exec(f[0]);
if(a&&b&&a[2]==b[2]&&a[1].slice(-1)==b[1].slice(-1)){L[L.length-2]=a[1]+a[2]+" (x"+((+a[3]||1)+(+b[3]||1))+" to "+(b[4]||b[1].replace(" ",""))+")";f.shift()}
L=L.slice(0,-1).concat(f);if(L.length>M)L=L.slice(-(M-dl));T1.value=L.join("\n")}
if(ab)T1.scrollTop=T1.scrollHeight;return ci=e?3e3:Math.min(ci*1.5,8.3e3)});
document.addEventListener("visibilitychange",function(){if(!document.hidden)ci=3e3});
window._boost=function(){ci=3e3;csK(200)};
)JS";
#endif

// light canvas, picograph has no theme
static const char STATUS_BODY[] PROGMEM = R"HTML(
<style>
#blip{display:inline-block;width:.7em;height:.7em;border-radius:50%;background:var(--border);margin-right:.5em;vertical-align:middle;transition:background-color .08s ease-out,box-shadow .08s ease-out}
#blip.f{background:var(--blip,#0c9);box-shadow:0 0 6px var(--blip,#0c9)}
#snd{display:none;width:auto;padding:.2em .8em;font-size:.85em;float:right;margin:0 0 .5em .5em}
:root.crt #snd{display:inline-block}
</style>
<button id=snd>Sound: off</button>
<canvas id=g1></canvas>
<div id=g2></div>
<p id=tw class="a aw" role=alert style=display:none><b>&#9888; No counts detected</b> - check tube and input wiring.</p>
<p id=bw class="a aw" role=alert style=display:none><b>&#9888; Brownout reset detected</b> - check the power supply.</p>
<p id=al class=a role=alert style=display:none></p>
<div class=stat>
<div class=row><b>CPM</b><span><span id=blip></span><span id=cpm>-</span></span><b>CPS</b><span id=cs>-</span></div>
<div class=row><b><span class=usvL>&micro;Sv/h</span></b><span id=usv class=usv>-</span><b>Clicks</b><span id=tc>-</span></div>
<div class=row><b>Uptime</b><span id=upt>-</span><b>Signal</b><span id=rssi>-</span></div>
<div class=row id=envR style=display:none></div>
</div>
<h2>Console</h2>
<textarea readonly id=t1 wrap=off></textarea>
<details style="margin-top:.4em"><summary style="cursor:pointer;color:var(--muted);width:1.5em;list-style-position:inside">&nbsp;</summary>
<form id=cf style="display:flex;gap:.5em;margin-top:.4em" onsubmit="return cmdSend(event)">
<input id=ci aria-label=Command placeholder="cmd" style="flex:1;font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,'Liberation Mono',monospace;font-size:.95em" autocomplete=off spellcheck=false>
<button type=submit>Send</button>
</form>
</details>
)HTML"
#if !CORIUM_HAS_FEW_SOCKETS
R"HTML(<script src=/pgjs)HTML" CORIUM_CACHE_BUST R"HTML(></script>
)HTML"
#endif
R"HTML(<script src=/js)HTML" CORIUM_CACHE_BUST R"HTML(></script>
)HTML";

static void status_seed(EGHttpResponse& res) {
  int bo = corium::DeviceInfo::resetReason() == corium::DeviceInfo::RR_BROWNOUT;
  char buf[400];
  size_t pos = 0;
  advancePos(pos, snprintf_P(buf, sizeof(buf),
              PSTR("<script>var w=window;w.CHIPID=\"%s\";w.GPIN=%d;w.BO=%d;w._seedHist=["),
              corium::DeviceInfo::chipId(), gcounter.input_pin(), bo), sizeof(buf));
  int n = gcounter.cpm_history.size();
  for (int i = 0; i < n && pos + sizeof(",-2147483648") <= sizeof(buf); i++) {
    advancePos(pos, snprintf_P(buf + pos, sizeof(buf) - pos, i ? PSTR(",%d") : W_FMT_D,
                gcounter.cpm_history[i]), sizeof(buf));
  }
  res.sendChunk(buf, pos);
  res.sendChunk(F("]</script>"));
}

static void hStatus(EGHttpRequest& req, EGHttpResponse& res, void*) {
  corium::WebPortal::beginPage(res, F("Status"), corium::DeviceInfo::displayName());
  status_seed(res);
  if (!corium::Clock::synced) res.sendChunk(F("<p><a href=/network#time>Clock not set</a></p>"));
  res.sendChunk(FPSTR(STATUS_BODY));
  corium::WebPortal::endPage(res, true);
}

static void hJs(EGHttpRequest& req, EGHttpResponse& res, void*) {
#if EG_GZ_JS_BUNDLE
  corium::WebPortal::sendGz(res, FPSTR(HTTP_CT_JS), JS_BUNDLE_GZ, JS_BUNDLE_GZ_LEN);
#else
  res.addHeader(FPSTR(HTTP_H_CACHE), FPSTR(HTTP_CACHE_FOREVER));
  res.beginChunked(200, FPSTR(HTTP_CT_JS));
#if CORIUM_HAS_FEW_SOCKETS
  res.sendChunk(FPSTR(picographJS));
#endif
  res.sendChunk(FPSTR(cmdJS));
  res.sendChunk(FPSTR(statusJS));
  res.endChunked();
#endif
}

static const char R_STATUS[]   PROGMEM = "/status";
static const char R_JS[]       PROGMEM = "/js";
static const char R_CLICKS[]   PROGMEM = "/clicks";
static const char R_LASTDATA[] PROGMEM = "/lastdata";
static const char R_JSON[]     PROGMEM = "/json";
static const char R_HIST[]     PROGMEM = "/hist";
static const char R_HISTJS[]   PROGMEM = "/histjs";
static const char R_LIFE[]     PROGMEM = "/life/reset";
static const char R_PAUSE[]    PROGMEM = "/pause";

static const corium::WebRoute ROUTES[] PROGMEM = {
  {R_STATUS,   hStatus,    EGHttpRequest::GET},
  {R_JS,       hJs,        EGHttpRequest::GET},
  {R_CLICKS,   hClicks,    EGHttpRequest::GET},
  {R_LASTDATA, hLastData,  EGHttpRequest::GET},
  {R_JSON,     hJson,      EGHttpRequest::GET},
  {R_HIST,     hHistory,   EGHttpRequest::GET},
  {R_HISTJS,   hHistJs,    EGHttpRequest::GET},
  {R_LIFE,     hLifeReset, EGHttpRequest::POST},
  {R_PAUSE,    hPause,     EGHttpRequest::GET},
};

void CounterRoutes::registerRoutes(EGHttpServer& http) {
  corium::WebPortal::on(http, ROUTES, sizeof(ROUTES) / sizeof(ROUTES[0]));
#if GEIGER_IS_TEST(GEIGER_TYPE)
  http.on(F("/cpm"),      EGHttpRequest::GET,  hSetCPM);
#endif
}
#endif
