#include "web_portal.h"

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <string.h>

#include "config.h"
#include "settings_store.h"

namespace {

const char kApHtml[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="tr">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Mini Finans Bilgisayarı - Wi-Fi Kurulum</title>
<style>
  :root{--bg:#0d1117;--card:#161b22;--bd:#30363d;--txt:#e6edf3;--mut:#8b949e;--acc:#2f81f7;--ok:#3fb950;--err:#f85149}
  *{box-sizing:border-box}
  body{margin:0;padding:20px;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--txt);display:flex;justify-content:center}
  .wrap{width:100%;max-width:420px;background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:20px}
  h1{margin:0 0 6px;font-size:20px}
  p{margin:0 0 16px;color:var(--mut);font-size:14px}
  label{display:block;font-size:13px;color:var(--mut);margin:12px 0 6px}
  input,select,button{width:100%;padding:10px 12px;border-radius:8px;border:1px solid var(--bd);background:#0d1117;color:var(--txt);font-size:15px}
  button{background:var(--acc);border:none;font-weight:600;cursor:pointer;margin-top:16px}
  button.sec{background:#21262d;border:1px solid var(--bd);margin-top:8px}
  .net{display:flex;justify-content:space-between;align-items:center;padding:9px 10px;border:1px solid var(--bd);border-radius:8px;margin-top:6px;cursor:pointer;font-size:14px}
  .net:hover{border-color:var(--acc)}
  .modal{position:fixed;inset:0;background:rgba(0,0,0,.72);display:none;align-items:center;justify-content:center;padding:16px;z-index:20}
  .modal-in{width:100%;max-width:420px;background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:16px}
  .modal-hd{display:flex;align-items:center;justify-content:space-between;gap:8px;margin-bottom:10px}
  .modal-hd h2{margin:0;font-size:16px}
  .modal-btns{display:flex;gap:6px}
  .modal-btns button{width:auto;margin:0;padding:6px 10px;font-size:13px}
  .net-list{max-height:55vh;overflow-y:auto}
  .msg{margin-top:14px;font-size:14px;padding:10px;border-radius:8px;display:none}
  .msg.ok{display:block;background:rgba(63,185,80,.15);color:var(--ok)}
  .msg.err{display:block;background:rgba(248,81,73,.15);color:var(--err)}
</style>
</head>
<body>
<div class="wrap">
  <h1>Mini Finans Kurulum</h1>
  <p>Cihazın internete bağlanacağı Wi-Fi ağını seçin veya adını girin.</p>
  <form onsubmit="saveWifi(event)">
    <label for="ssid">Wi-Fi Adı (SSID)</label>
    <input id="ssid" required maxlength="63" placeholder="Ağ adını girin">
    <button class="sec" type="button" onclick="openWifiModal()">Wi-Fi Ağlarını Listele</button>
    <label for="pass">Wi-Fi Şifresi</label>
    <input id="pass" type="password" maxlength="63" placeholder="Şifre (açık ağ ise boş)">
    <button type="submit">Kaydet ve Bağlan</button>
  </form>
  <div id="msg" class="msg"></div>
</div>
<div id="wifiModal" class="modal" onclick="if(event.target===this)closeWifiModal()">
  <div class="modal-in">
    <div class="modal-hd">
      <h2>Wi-Fi Ağları</h2>
      <div class="modal-btns">
        <button class="sec" type="button" onclick="scanWifi()">Yenile</button>
        <button class="sec" type="button" onclick="closeWifiModal()">Kapat</button>
      </div>
    </div>
    <div id="nets" class="net-list"></div>
  </div>
</div>
<script>
function openWifiModal(){
  document.getElementById('wifiModal').style.display='flex';
  scanWifi();
}
function closeWifiModal(){
  document.getElementById('wifiModal').style.display='none';
}
async function scanWifi(){
  const box=document.getElementById('nets');
  box.innerHTML='<p style="margin:8px 0">Taranıyor...</p>';
  try{
    const r=await fetch('/api/wifi-scan');
    const list=await r.json();
    if(!list.length){box.innerHTML='<p style="margin:8px 0">Ağ bulunamadı.</p>';return;}
    box.innerHTML='';
    list.forEach(n=>{
      const row=document.createElement('div');
      row.className='net';
      row.onclick=()=>pick(n.ssid);
      const nameEl=document.createElement('span');
      nameEl.textContent=n.ssid;
      const sigEl=document.createElement('span');
      sigEl.textContent=n.rssi+' dBm'+(n.enc?' 🔒':'');
      row.appendChild(nameEl);
      row.appendChild(sigEl);
      box.appendChild(row);
    });
  }catch(e){box.innerHTML='<p style="margin:8px 0">Tarama hatası.</p>';}
}
function pick(s){
  document.getElementById('ssid').value=s;
  closeWifiModal();
  document.getElementById('pass').focus();
}
async function saveWifi(ev){
  ev.preventDefault();
  const m=document.getElementById('msg');
  m.className='msg';m.textContent='Kaydediliyor...';m.style.display='block';
  const ssid=document.getElementById('ssid').value.trim();
  const pass=document.getElementById('pass').value;
  try{
    const r=await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid,pass})});
    const d=await r.json();
    if(d.ok){
      m.className='msg ok';
      m.textContent='Kaydedildi! Cihaz yeniden başlatılıyor. Kısa süre sonra http://finans.local adresini açabilirsiniz.';
    }else{
      m.className='msg err';m.textContent=d.error||'Kayıt başarısız';
    }
  }catch(e){m.className='msg err';m.textContent='Bağlantı hatası';}
}
</script>
</body>
</html>)rawliteral";

const char kDashboardHtml[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="tr">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Mini Finans Bilgisayarı</title>
<style>
  :root{--bg:#0d1117;--card:#161b22;--card2:#1c222b;--bd:#30363d;--txt:#e6edf3;--mut:#8b949e;--acc:#2f81f7;--ok:#3fb950;--err:#f85149;--warn:#d29922}
  *{box-sizing:border-box}
  body{margin:0;padding:16px;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--txt)}
  .wrap{max-width:1080px;margin:0 auto}
  .top{display:flex;flex-wrap:wrap;gap:12px;align-items:center;justify-content:space-between;margin-bottom:16px}
  .title h1{margin:0;font-size:20px}
  .sub{font-size:13px;color:var(--mut);margin-top:2px}
  .btns{display:flex;gap:8px;flex-wrap:wrap}
  button,select,input{font-family:inherit;border-radius:8px;border:1px solid var(--bd);background:#0d1117;color:var(--txt);padding:8px 12px;font-size:14px}
  button{background:#21262d;cursor:pointer;font-weight:600}
  button.pri{background:var(--acc);border-color:var(--acc)}
  button.danger{background:rgba(248,81,73,.18);border-color:var(--err);color:var(--err)}
  button.active{background:var(--acc);border-color:var(--acc)}
  button:hover{filter:brightness(1.1)}
  .alarm-banner{display:none;align-items:center;justify-content:space-between;gap:12px;flex-wrap:wrap;background:rgba(248,81,73,.15);border:2px solid var(--err);border-radius:12px;padding:14px 16px;margin-bottom:16px;animation:pulse 1.4s infinite}
  @keyframes pulse{0%,100%{box-shadow:0 0 0 0 rgba(248,81,73,.35)}50%{box-shadow:0 0 18px 2px rgba(248,81,73,.25)}}
  .controls{display:flex;flex-wrap:wrap;gap:8px;align-items:center;background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:12px;margin-bottom:16px}
  .grid3{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:12px;margin-bottom:16px}
  .card{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:14px;cursor:pointer;transition:border-color .15s}
  .card:hover,.card.sel{border-color:var(--acc)}
  .card.triggered{border-color:var(--err);background:rgba(248,81,73,.08)}
  .c-head{display:flex;justify-content:space-between;align-items:center;margin-bottom:6px}
  .c-sym{font-size:12px;color:var(--mut)}
  .c-price{font-size:22px;font-weight:700;margin:4px 0}
  .pos{color:var(--ok)}.neg{color:var(--err)}.mut{color:var(--mut)}
  .badge{display:inline-block;margin-top:6px;padding:3px 8px;border-radius:999px;font-size:11px;border:1px solid var(--bd);background:var(--card2);color:var(--mut)}
  .badge.armed{border-color:var(--warn);color:#f0c674}
  .badge.fired{border-color:var(--err);color:var(--err);background:rgba(248,81,73,.15)}
  .spark{width:100%;height:42px;margin-top:6px;display:block}
  .panel{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:16px;margin-bottom:16px}
  .panel h2{margin:0 0 12px;font-size:16px}
  .chart-svg{width:100%;height:190px;background:#0d1117;border:1px solid var(--bd);border-radius:8px;display:block}
  .slot-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(235px,1fr));gap:12px}
  .slot-box{background:var(--card2);border:1px solid var(--bd);border-radius:10px;padding:12px}
  .slot-box h3{margin:0 0 8px;font-size:14px;display:flex;justify-content:space-between;align-items:center}
  .fld{margin-bottom:8px}
  .fld label{display:block;font-size:12px;color:var(--mut);margin-bottom:3px}
  .fld input,.fld select{width:100%;padding:7px 9px;font-size:13px}
  .alarm-box{margin-top:10px;padding-top:10px;border-top:1px dashed var(--bd)}
  .row{display:flex;gap:8px;align-items:center;flex-wrap:wrap}
  .audio-bar{margin-top:14px;padding-top:14px;border-top:1px solid var(--bd);display:flex;flex-wrap:wrap;gap:14px;align-items:center;justify-content:space-between}
  .toast{position:fixed;bottom:16px;right:16px;background:var(--card2);border:1px solid var(--acc);padding:10px 14px;border-radius:8px;font-size:14px;display:none;z-index:20}
  .modal{position:fixed;inset:0;background:rgba(0,0,0,.7);display:none;align-items:center;justify-content:center;padding:16px;z-index:30}
  .modal-in{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:16px;width:100%;max-width:460px}
  .hit{display:flex;justify-content:space-between;padding:8px 10px;border:1px solid var(--bd);border-radius:8px;margin-top:6px;cursor:pointer;font-size:13px}
  .hit:hover{border-color:var(--acc)}
</style>
</head>
<body>
<div class="wrap">
  <div class="top">
    <div class="title">
      <h1>Mini Finans Bilgisayarı</h1>
      <div class="sub" id="netInfo">Bağlanıyor...</div>
    </div>
    <div class="btns">
      <button onclick="ctrl('refresh',0,0)">Verileri Yenile</button>
      <button class="danger" onclick="resetWifi()">Wi-Fi Sıfırla</button>
    </div>
  </div>

  <div id="alarmBanner" class="alarm-banner">
    <div>
      <strong id="alarmBannerTitle" style="color:var(--err);font-size:16px">Fiyat Alarmı!</strong>
      <div id="alarmBannerDesc" class="sub" style="color:var(--txt);margin-top:4px"></div>
    </div>
    <button class="danger" onclick="dismissAlarm()">Alarmı Sustur / Kapat</button>
  </div>

  <div class="controls">
    <span style="font-size:13px;color:var(--mut);margin-right:4px">Ekran Kontrol:</span>
    <button id="btnDash" onclick="ctrl('dashboard',0,0)">Ana Ekran</button>
    <button id="r0" onclick="ctrl('range',curSlot,0)">1G</button>
    <button id="r1" onclick="ctrl('range',curSlot,1)">1H</button>
    <button id="r2" onclick="ctrl('range',curSlot,2)">1A</button>
    <button id="r3" onclick="ctrl('range',curSlot,3)">1Y</button>
    <span class="sub" id="screenBadge" style="margin-left:auto"></span>
  </div>

  <div class="grid3" id="cards"></div>

  <div class="panel" id="detailPanel" style="display:none">
    <div class="row" style="justify-content:space-between;margin-bottom:8px">
      <h2 id="detailTitle" style="margin:0">Detay Grafik</h2>
      <span id="detailStats" class="sub"></span>
    </div>
    <svg id="detailSvg" class="chart-svg" viewBox="0 0 600 180" preserveAspectRatio="none"></svg>
  </div>

  <div class="panel">
    <h2>3 Enstrüman &amp; Fiyat Alarmı Ayarları</h2>
    <div class="slot-grid" id="slotEditors"></div>

    <div class="audio-bar">
      <div class="row" style="gap:14px">
        <label style="font-size:13px;color:var(--mut)">Yenileme (sn):
          <input id="refreshSec" type="number" min="10" max="600" style="width:82px;margin-left:6px">
        </label>
        <label style="font-size:13px;color:var(--mut)">Alarm Sesi:
          <select id="soundMode" style="margin-left:6px">
            <option value="0">Türkçe Sesli Uyarı</option>
            <option value="2">Sessiz (Sadece Ekran)</option>
          </select>
        </label>
        <label style="font-size:13px;color:var(--mut);display:flex;align-items:center;gap:8px">
          Ses Seviyesi:
          <input id="soundVol" type="range" min="10" max="100" step="5" style="width:110px;padding:0" oninput="document.getElementById('volVal').textContent=this.value+'%'">
          <span id="volVal" style="color:var(--txt);min-width:34px">85%</span>
        </label>
      </div>
      <div class="row">
        <button type="button" onclick="testAudio(1)">Test: Üstüne Çıktı</button>
        <button type="button" onclick="testAudio(2)">Test: Altına Düştü</button>
        <button class="pri" onclick="saveConfig()">Kaydet ve Uygula</button>
      </div>
    </div>
  </div>

  <div class="panel">
    <h2>Sistem Durumu</h2>
    <div class="sub" id="sysInfo">Yükleniyor...</div>
  </div>
</div>

<div id="searchModal" class="modal" onclick="if(event.target===this)closeSearch()">
  <div class="modal-in">
    <h3 style="margin:0 0 10px">Yahoo Sembol Ara (Slot <span id="searchSlotNum"></span>)</h3>
    <div class="row">
      <input id="searchQ" placeholder="Örn: aselsan, thy, nvidia, gold" style="flex:1" onkeydown="if(event.key==='Enter')doSearch()">
      <button class="pri" onclick="doSearch()">Ara</button>
      <button onclick="closeSearch()">Kapat</button>
    </div>
    <div id="searchHits" style="margin-top:8px"></div>
  </div>
</div>

<div id="toast" class="toast"></div>

<script>
const PRESETS=[
  {n:'Gram Altın TL',s:'GRAM_GOLD_TRY',l:'GR ALTIN',sh:'GR ALT',c:'TRY'},
  {n:'Ons Altın ($)',s:'GC=F',l:'ONS ALTIN',sh:'ALTIN',c:'USD'},
  {n:'Gümüş ($)',s:'SI=F',l:'GUMUS',sh:'GUMUS',c:'USD'},
  {n:'Dolar / TL',s:'USDTRY=X',l:'USD/TRY',sh:'USD/TL',c:'TRY'},
  {n:'Euro / TL',s:'EURTRY=X',l:'EUR/TRY',sh:'EUR/TL',c:'TRY'},
  {n:'Bitcoin ($)',s:'BTC-USD',l:'BITCOIN',sh:'BTC',c:'USD'},
  {n:'Ethereum ($)',s:'ETH-USD',l:'ETHEREUM',sh:'ETH',c:'USD'},
  {n:'BIST 100',s:'XU100.IS',l:'BIST 100',sh:'BIST',c:'TRY'},
  {n:'THY (THYAO.IS)',s:'THYAO.IS',l:'THYAO',sh:'THY',c:'TRY'},
  {n:'Aselsan (ASELS.IS)',s:'ASELS.IS',l:'ASELSAN',sh:'ASELS',c:'TRY'},
  {n:'Garanti (GARAN.IS)',s:'GARAN.IS',l:'GARANTI',sh:'GARAN',c:'TRY'},
  {n:'Tüpraş (TUPRS.IS)',s:'TUPRS.IS',l:'TUPRAS',sh:'TUPRS',c:'TRY'},
  {n:'Apple (AAPL)',s:'AAPL',l:'APPLE',sh:'AAPL',c:'USD'},
  {n:'Nvidia (NVDA)',s:'NVDA',l:'NVIDIA',sh:'NVDA',c:'USD'},
  {n:'Tesla (TSLA)',s:'TSLA',l:'TESLA',sh:'TSLA',c:'USD'},
  {n:'NASDAQ (^IXIC)',s:'^IXIC',l:'NASDAQ',sh:'IXIC',c:'USD'}
];

let curSlot=0, formLoaded=false, searchTarget=0, pollTimer=null, pollSec=0;

function scheduleStatePoll(sec){
  const safeSec=Math.max(10,Math.min(600,Number(sec)||120));
  if(pollTimer&&pollSec===safeSec) return;
  if(pollTimer) clearInterval(pollTimer);
  pollSec=safeSec;
  pollTimer=setInterval(refreshState,safeSec*1000);
}

function toast(t){
  const el=document.getElementById('toast');
  el.textContent=t;el.style.display='block';
  clearTimeout(window._tt);window._tt=setTimeout(()=>el.style.display='none',2800);
}

function fmtPrice(v,cur){
  if(v==null||!isFinite(v)||v<=0) return '---';
  const d=v>=1000?1:(v>=100?2:3);
  return v.toLocaleString('tr-TR',{minimumFractionDigits:d,maximumFractionDigits:d})+' '+(cur||'');
}

function fmtLimit(v){
  return (v!=null&&isFinite(v)&&v>0)?v.toString():'';
}

function svgPolyline(pts,w,h,pad,color){
  if(!pts||pts.length<2) return '';
  let mn=Math.min(...pts),mx=Math.max(...pts),sp=mx-mn||1;
  const coords=pts.map((v,i)=>{
    const x=pad+i*(w-2*pad)/(pts.length-1);
    const y=(h-pad)-((v-mn)/sp)*(h-2*pad);
    return x.toFixed(1)+','+y.toFixed(1);
  }).join(' ');
  return `<polyline fill="none" stroke="${color}" stroke-width="2" points="${coords}"/>`;
}

function renderEditors(cfg){
  const host=document.getElementById('slotEditors');
  host.innerHTML=cfg.slots.map((s,i)=>`
    <div class="slot-box">
      <h3>Slot ${i+1} <button type="button" style="padding:3px 8px;font-size:12px" onclick="openSearch(${i})">Değiştir</button></h3>
      <div class="fld"><label>Hazır Şablon</label>
        <select onchange="applyPreset(${i},this.value)">
          <option value="">-- Şablon Seç --</option>
          ${PRESETS.map((p,pi)=>`<option value="${pi}" ${p.s===s.symbol?'selected':''}>${p.n}</option>`).join('')}
        </select>
      </div>
      <div class="row">
        <div class="fld" style="flex:1"><label>Yahoo Sembolü</label><input id="sym_${i}" value="${s.symbol}" data-orig="${s.symbol}" maxlength="23"></div>
        <div class="fld" style="width:82px"><label>Kısa</label><input id="sh_${i}" value="${s.shortLabel}" maxlength="7"></div>
      </div>
      <input type="hidden" id="lbl_${i}" value="${s.label}">
      <input type="hidden" id="cur_${i}" value="${s.currency}">
      <div class="alarm-box">
        <label style="font-size:12px;display:flex;align-items:center;gap:6px;margin-bottom:6px;cursor:pointer">
          <input id="aen_${i}" type="checkbox" style="width:auto" ${s.alarmEnabled?'checked':''}>
          <span>Fiyat Alarmı Aktif</span>
        </label>
        <div class="row">
          <div class="fld" style="flex:1;margin-bottom:0"><label>Üst Limit (&ge;)</label>
            <input id="ahi_${i}" type="number" step="any" min="0" placeholder="ör: 55.00" value="${fmtLimit(s.alarmAbove)}">
          </div>
          <div class="fld" style="flex:1;margin-bottom:0"><label>Alt Limit (&le;)</label>
            <input id="alo_${i}" type="number" step="any" min="0" placeholder="boş=pasif" value="${fmtLimit(s.alarmBelow)}">
          </div>
        </div>
      </div>
    </div>`).join('');
  document.getElementById('refreshSec').value=cfg.refreshIntervalSec;
  document.getElementById('soundMode').value=(cfg.soundMode===2)?'2':'0';
  const vol=cfg.soundVolume!=null?cfg.soundVolume:85;
  document.getElementById('soundVol').value=vol;
  document.getElementById('volVal').textContent=vol+'%';
  formLoaded=true;
}

function applyPreset(i,idx){
  if(idx==='') return;
  const p=PRESETS[Number(idx)];
  const symEl=document.getElementById('sym_'+i);
  symEl.value=p.s;
  symEl.setAttribute('data-orig',p.s);
  document.getElementById('lbl_'+i).value=p.l;
  document.getElementById('sh_'+i).value=p.sh;
  document.getElementById('cur_'+i).value=p.c;
}

function alarmBadgeHtml(s,isTriggered){
  if(!s.alarmEnabled) return '';
  const parts=[];
  if(s.alarmAbove>0) parts.push('≥ '+s.alarmAbove);
  if(s.alarmBelow>0) parts.push('≤ '+s.alarmBelow);
  if(!parts.length) return '';
  return `<div class="badge ${isTriggered?'fired':'armed'}">🔔 ${parts.join(' | ')}</div>`;
}

async function refreshState(){
  try{
    const r=await fetch('/api/state');
    const st=await r.json();
    curSlot=st.activeSlot||0;
    window._lastIp=st.ip;
    window._failCount=0;

    document.getElementById('netInfo').innerHTML=
      `IP: <a href="http://${st.ip}" style="color:var(--acc);text-decoration:none">http://${st.ip}</a>  |  http://finans.local  |  Wi-Fi: ${st.rssi} dBm`;
    document.getElementById('btnDash').className=(st.viewMode==='dashboard')?'active':'';
    for(let i=0;i<4;i++){
      document.getElementById('r'+i).className=(st.viewMode==='detail'&&st.activeRange===i)?'active':'';
    }
    document.getElementById('screenBadge').textContent=
      st.viewMode==='dashboard'?'Ekran: 3\'lü Dashboard':`Ekran: Detay (${st.slots[curSlot].label})`;

    const alm=st.activeAlarm||{};
    const banner=document.getElementById('alarmBanner');
    if(alm.active){
      banner.style.display='flex';
      const dirTxt=alm.direction===2?'Hedef Altına Düştü':'Hedef Üstüne Çıktı';
      document.getElementById('alarmBannerTitle').textContent=`⚠ ${alm.label} — ${dirTxt}`;
      document.getElementById('alarmBannerDesc').textContent=
        `Anlık: ${fmtPrice(alm.triggerPrice,alm.currency)}  |  Limit: ${fmtPrice(alm.targetPrice,alm.currency)}`;
    }else{
      banner.style.display='none';
    }

    document.getElementById('cards').innerHTML=st.slots.map((s,i)=>{
      const q=st.quotes[i]||{};
      const cls=q.dayChangePct>=0?'pos':'neg';
      const wcls=q.weekChangePct>=0?'pos':'neg';
      const col=q.dayChangePct>=0?'#3fb950':'#f85149';
      const sel=(st.viewMode==='detail'&&st.activeSlot===i)?'sel':'';
      const trig=(alm.active&&alm.slotIndex===i);
      return `<div class="card ${sel} ${trig?'triggered':''}" onclick="ctrl('detail',${i},stRange())">
        <div class="c-head"><strong>${s.label}</strong><span class="c-sym">${s.symbol}</span></div>
        <div class="c-price">${q.valid?fmtPrice(q.price,q.currency):'Yükleniyor...'}</div>
        <div style="font-size:13px">
          Gün: <span class="${cls}">${q.valid?(q.dayChangePct>=0?'+':'')+q.dayChangePct.toFixed(2)+'%':'--'}</span>
          &nbsp;|&nbsp;
          5G: <span class="${wcls}">${q.valid?(q.weekChangePct>=0?'+':'')+q.weekChangePct.toFixed(2)+'%':'--'}</span>
        </div>
        ${alarmBadgeHtml(s,trig)}
        <svg class="spark" viewBox="0 0 200 42" preserveAspectRatio="none">${svgPolyline(q.spark||[],200,42,3,col)}</svg>
      </div>`;
    }).join('');
    window._lastRange=st.activeRange||1;

    const dp=document.getElementById('detailPanel');
    if(st.viewMode==='detail'&&st.detail){
      dp.style.display='block';
      const c=st.detail;
      const rNames=['1G','1H','1A','1Y'];
      document.getElementById('detailTitle').textContent=`${c.label} (${c.symbol}) - ${rNames[c.range]||'1H'}`;
      document.getElementById('detailStats').textContent=
        c.valid?`${fmtPrice(c.price,c.currency)} | Dönem: ${c.periodChangePct>=0?'+':''}${c.periodChangePct.toFixed(2)}% | Min: ${c.periodMin.toFixed(2)} Max: ${c.periodMax.toFixed(2)}`:'Grafik yükleniyor...';
      const col=c.periodChangePct>=0?'#3fb950':'#f85149';
      document.getElementById('detailSvg').innerHTML=c.valid?svgPolyline(c.points||[],600,180,10,col):'';
    }else{
      dp.style.display='none';
    }

    if(!formLoaded){renderEditors(st);}
    scheduleStatePoll(st.refreshIntervalSec);

    document.getElementById('sysInfo').textContent=
      `ESP32-C3 Heap Boş: ${st.freeHeapKb} KB  |  Maks Blok: ${st.maxAllocKb} KB  |  Çalışma Süresi: ${st.uptimeSec} sn`;
  }catch(e){
    if(!pollTimer) scheduleStatePoll(120);
    window._failCount=(window._failCount||0)+1;
    if(window._failCount>=2&&window._lastIp&&location.hostname.endsWith('.local')){
      document.getElementById('netInfo').innerHTML=
        `mDNS yanıt vermiyor — doğrudan IP ile açın: <a href="http://${window._lastIp}" style="color:var(--acc)">http://${window._lastIp}</a>`;
    }
  }
}

function stRange(){return window._lastRange!=null?window._lastRange:1;}

async function ctrl(action,slot,range){
  await fetch('/api/control',{method:'POST',headers:{'Content-Type':'application/json'},
    body:JSON.stringify({action,slot,range})});
  setTimeout(refreshState,250);
}

async function dismissAlarm(){
  await fetch('/api/alarm/dismiss',{method:'POST'});
  toast('Alarm susturuldu');
  setTimeout(refreshState,200);
}

async function testAudio(dir){
  const mode=Number(document.getElementById('soundMode').value)||0;
  if(mode===2){toast('Sessiz mod seçili — ses çalınmadı');return;}
  const volume=Number(document.getElementById('soundVol').value)||60;
  await fetch('/api/audio/test',{method:'POST',headers:{'Content-Type':'application/json'},
    body:JSON.stringify({mode,dir,volume})});
  toast('Ses testi gönderildi...');
}

async function saveConfig(){
  const slots=[];
  const n=document.querySelectorAll('#slotEditors .slot-box').length||3;
  for(let i=0;i<n;i++){
    const symEl=document.getElementById('sym_'+i);
    const sym=symEl.value.trim();
    const origSym=symEl.getAttribute('data-orig')||'';
    let lbl=document.getElementById('lbl_'+i).value.trim();
    let cur=document.getElementById('cur_'+i).value.trim();
    if(sym!==origSym&&origSym!==''){
      lbl='';
      cur='';
    }
    const above=parseFloat(document.getElementById('ahi_'+i).value);
    const below=parseFloat(document.getElementById('alo_'+i).value);
    slots.push({
      symbol:sym,
      label:lbl,
      shortLabel:document.getElementById('sh_'+i).value.trim(),
      currency:cur,
      alarmEnabled:document.getElementById('aen_'+i).checked,
      alarmAbove:isFinite(above)&&above>0?above:0,
      alarmBelow:isFinite(below)&&below>0?below:0
    });
  }
  const refSec=Math.max(10,Math.min(600,Number(document.getElementById('refreshSec').value)||120));
  const body={
    refreshIntervalSec:refSec,
    soundMode:Number(document.getElementById('soundMode').value)||0,
    soundVolume:Number(document.getElementById('soundVol').value)||85,
    slots
  };
  toast('Ayarlar kaydediliyor...');
  const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
  const d=await r.json();
  if(d.ok){
    formLoaded=false;
    scheduleStatePoll(refSec);
    toast('Ayarlar ve alarmlar uygulandı!');
    refreshState();
  }
  else{toast('Hata: '+(d.error||'kaydedilemedi'));}
}

function openSearch(slotIdx){
  searchTarget=slotIdx;
  document.getElementById('searchSlotNum').textContent=slotIdx+1;
  document.getElementById('searchHits').innerHTML='';
  document.getElementById('searchModal').style.display='flex';
  document.getElementById('searchQ').focus();
}
function closeSearch(){document.getElementById('searchModal').style.display='none';}

async function doSearch(){
  const q=document.getElementById('searchQ').value.trim();
  if(!q) return;
  const box=document.getElementById('searchHits');
  box.innerHTML='<p class="sub">Aranıyor...</p>';
  const r=await fetch('/api/search?q='+encodeURIComponent(q));
  const d=await r.json();
  const hits=d.hits||[];
  if(!hits.length){box.innerHTML='<p class="sub">Sonuç bulunamadı.</p>';return;}
  box.innerHTML=hits.map(h=>`
    <div class="hit" onclick="pickHit('${h.symbol.replace(/'/g,"\\'")}','${h.shortName.replace(/'/g,"\\'")}')">
      <span><strong>${h.symbol}</strong> — ${h.shortName}</span>
      <span class="mut">${h.exchange}</span>
    </div>`).join('');
}

function pickHit(sym,name){
  const i=searchTarget;
  const symEl=document.getElementById('sym_'+i);
  symEl.value=sym;
  symEl.setAttribute('data-orig',sym);
  const clean=name.toUpperCase().replace(/[^A-Z0-9 ]/g,'').trim();
  document.getElementById('lbl_'+i).value=(clean||sym).slice(0,11);
  document.getElementById('sh_'+i).value=sym.split('.')[0].slice(0,6);
  document.getElementById('cur_'+i).value=sym.endsWith('.IS')?'TRY':'USD';
  closeSearch();
  toast('Sembol seçildi, alarm ayarlarını kontrol edip Kaydet\'e basın.');
}

async function resetWifi(){
  if(!confirm('Wi-Fi bilgileri silinip kurulum (AP) moduna geçilsin mi?')) return;
  await fetch('/api/wifi/reset',{method:'POST'});
  toast('Wi-Fi sıfırlandı. Cihaz kurulum modunda yeniden başlıyor...');
}

refreshState();
</script>
</body>
</html>)rawliteral";

}  // namespace

WebPortal::WebPortal()
    : server_(80),
      apMode_(false),
      started_(false),
      rebootPending_(false),
      rebootAtMs_(0) {
    mdnsHost_[0] = '\0';
}

void WebPortal::sendJson(int code, const String &json) {
    server_.sendHeader("Cache-Control", "no-store");
    server_.send(code, "application/json; charset=utf-8", json);
}

void WebPortal::scheduleReboot(uint32_t delayMs) {
    rebootPending_ = true;
    rebootAtMs_ = millis() + delayMs;
}

void WebPortal::registerCommonWifiRoutes() {
    server_.on("/api/wifi-scan", HTTP_GET, [this]() { handleWifiScan(); });
    server_.on("/api/wifi", HTTP_POST, [this]() { handleWifiSave(); });
}

void WebPortal::registerStaRoutes() {
    server_.on("/", HTTP_GET, [this]() {
        server_.send_P(200, "text/html; charset=utf-8", kDashboardHtml);
    });
    server_.on("/api/state", HTTP_GET, [this]() { handleGetState(); });
    server_.on("/api/config", HTTP_POST, [this]() { handleSaveConfig(); });
    server_.on("/api/control", HTTP_POST, [this]() { handleControl(); });
    server_.on("/api/search", HTTP_GET, [this]() { handleSearch(); });
    server_.on("/api/alarm/dismiss", HTTP_POST, [this]() { handleDismissAlarm(); });
    server_.on("/api/audio/test", HTTP_POST, [this]() { handleTestAudio(); });
    server_.on("/api/wifi/reset", HTTP_POST, [this]() { handleWifiReset(); });
    registerCommonWifiRoutes();
    server_.onNotFound([this]() { sendJson(404, "{\"ok\":false,\"error\":\"Not found\"}"); });
}

bool WebPortal::beginAp(const char *apSsid, const WebPortalHooks &hooks) {
    hooks_ = hooks;
    apMode_ = true;
    rebootPending_ = false;

    WiFi.persistent(false);
    WiFi.disconnect(false, false);
    WiFi.mode(WIFI_AP_STA);
    WiFi.setSleep(false);
    delay(100);
    WiFi.setTxPower(static_cast<wifi_power_t>(WIFI_TX_POWER_LEVEL));
    if (!WiFi.softAP(apSsid, nullptr, AP_WIFI_CHANNEL, 0, 4)) {
        Serial.println("[WEB] SoftAP baslatilamadi.");
        return false;
    }
    WiFi.setTxPower(static_cast<wifi_power_t>(WIFI_TX_POWER_LEVEL));
    delay(100);

    const IPAddress apIp = WiFi.softAPIP();
    dns_.start(53, "*", apIp);

    server_.stop();
    server_.on("/", HTTP_GET, [this]() {
        server_.send_P(200, "text/html; charset=utf-8", kApHtml);
    });
    registerCommonWifiRoutes();
    server_.onNotFound([this, apIp]() {
        server_.sendHeader("Location", String("http://") + apIp.toString() + "/", true);
        server_.send(302, "text/plain", "");
    });
    server_.begin();

    started_ = true;
    Serial.printf("[WEB] AP Captive Portal acik: SSID='%s' IP=%s txPower=%d\n",
                  apSsid, apIp.toString().c_str(), static_cast<int>(WiFi.getTxPower()));
    return true;
}

bool WebPortal::beginSta(const char *mdnsHost, const WebPortalHooks &hooks) {
    hooks_ = hooks;
    apMode_ = false;
    rebootPending_ = false;

    strlcpy(mdnsHost_, mdnsHost ? mdnsHost : "", sizeof(mdnsHost_));
    refreshMdns(true);

    server_.stop();
    registerStaRoutes();
    server_.begin();
    started_ = true;
    Serial.printf("[WEB] Dashboard hazir: http://%s\n", WiFi.localIP().toString().c_str());
    return true;
}

void WebPortal::refreshMdns(bool restart) {
    if (apMode_ || mdnsHost_[0] == '\0') {
        return;
    }
    if (restart) {
        MDNS.end();
        delay(20);
        if (MDNS.begin(mdnsHost_)) {
            MDNS.addService("http", "tcp", 80);
            Serial.printf("[WEB] mDNS aktif: http://%s.local\n", mdnsHost_);
        } else {
            Serial.println("[WEB] mDNS baslatilamadi.");
        }
        return;
    }

    char upBuf[16];
    snprintf(upBuf, sizeof(upBuf), "%lu", static_cast<unsigned long>(millis() / 1000));
    MDNS.addServiceTxt("http", "tcp", "t", static_cast<const char *>(upBuf));
}

void WebPortal::handleClient() {
    if (!started_) {
        return;
    }
    if (apMode_) {
        dns_.processNextRequest();
    }
    server_.handleClient();

    if (rebootPending_ && static_cast<int32_t>(millis() - rebootAtMs_) >= 0) {
        rebootPending_ = false;
        delay(50);
        ESP.restart();
    }
}

void WebPortal::handleWifiScan() {
    const int count = WiFi.scanNetworks();
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();

    if (count > 0) {
        for (int i = 0; i < count; ++i) {
            const String ssid = WiFi.SSID(i);
            if (ssid.isEmpty()) {
                continue;
            }
            bool dup = false;
            for (JsonObjectConst item : arr) {
                if (ssid == (item["ssid"] | "")) {
                    dup = true;
                    break;
                }
            }
            if (dup) {
                continue;
            }
            JsonObject obj = arr.add<JsonObject>();
            obj["ssid"] = ssid;
            obj["rssi"] = WiFi.RSSI(i);
            obj["enc"] = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
            if (arr.size() >= 15) {
                break;
            }
        }
    }
    WiFi.scanDelete();

    String json;
    serializeJson(doc, json);
    sendJson(200, json);
}

void WebPortal::handleWifiSave() {
    String ssid;
    String pass;

    if (server_.hasArg("plain") && !server_.arg("plain").isEmpty()) {
        JsonDocument doc;
        if (deserializeJson(doc, server_.arg("plain")) == DeserializationError::Ok) {
            ssid = doc["ssid"] | "";
            pass = doc["pass"] | "";
        }
    } else if (server_.hasArg("ssid")) {
        ssid = server_.arg("ssid");
        pass = server_.arg("pass");
    }

    ssid.trim();
    if (ssid.isEmpty()) {
        sendJson(400, "{\"ok\":false,\"error\":\"SSID bos olamaz\"}");
        return;
    }

    if (!hooks_.saveWifi || !hooks_.saveWifi(ssid.c_str(), pass.c_str())) {
        sendJson(500, "{\"ok\":false,\"error\":\"NVS kayit hatasi\"}");
        return;
    }

    sendJson(200, "{\"ok\":true}");
    scheduleReboot(1500);
}

void WebPortal::handleWifiReset() {
    if (hooks_.resetWifi) {
        hooks_.resetWifi();
    }
    sendJson(200, "{\"ok\":true}");
    scheduleReboot(1200);
}

void WebPortal::handleGetState() {
    String json = "{}";
    if (hooks_.getStateJson) {
        hooks_.getStateJson(json);
    }
    sendJson(200, json);
}

void WebPortal::handleSaveConfig() {
    if (!server_.hasArg("plain")) {
        sendJson(400, "{\"ok\":false,\"error\":\"Bos istek\"}");
        return;
    }

    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, server_.arg("plain"));
    if (err) {
        sendJson(400, "{\"ok\":false,\"error\":\"Gecersiz JSON\"}");
        return;
    }

    JsonArrayConst slotsArr = doc["slots"].as<JsonArrayConst>();
    if (slotsArr.isNull() || slotsArr.size() != SLOT_COUNT) {
        sendJson(400, "{\"ok\":false,\"error\":\"3 slot gerekli\"}");
        return;
    }

    AppSettings next;
    SettingsStore::populateDefaults(next);
    next.refreshIntervalSec = doc["refreshIntervalSec"] | DEFAULT_REFRESH_INTERVAL_SEC;
    next.soundMode = static_cast<AlertSoundMode>(doc["soundMode"] | 0);
    next.soundVolume = doc["soundVolume"] | DEFAULT_SOUND_VOLUME;

    for (size_t i = 0; i < SLOT_COUNT; ++i) {
        JsonObjectConst s = slotsArr[i];
        strlcpy(next.slots[i].symbol, s["symbol"] | "", sizeof(next.slots[i].symbol));
        strlcpy(next.slots[i].label, s["label"] | "", sizeof(next.slots[i].label));
        strlcpy(next.slots[i].shortLabel, s["shortLabel"] | "", sizeof(next.slots[i].shortLabel));
        strlcpy(next.slots[i].currency, s["currency"] | "", sizeof(next.slots[i].currency));
        next.slots[i].alarm.enabled = s["alarmEnabled"] | false;
        next.slots[i].alarm.abovePrice = s["alarmAbove"] | 0.0f;
        next.slots[i].alarm.belowPrice = s["alarmBelow"] | 0.0f;
    }

    SettingsStore::sanitize(next);

    String errMsg;
    if (!hooks_.saveConfig || !hooks_.saveConfig(next, errMsg)) {
        JsonDocument res;
        res["ok"] = false;
        res["error"] = errMsg.isEmpty() ? "Kayit hatasi" : errMsg;
        String out;
        serializeJson(res, out);
        sendJson(400, out);
        return;
    }

    sendJson(200, "{\"ok\":true}");
}

void WebPortal::handleControl() {
    String action;
    int slot = 0;
    int range = 1;

    if (server_.hasArg("plain") && !server_.arg("plain").isEmpty()) {
        JsonDocument doc;
        if (deserializeJson(doc, server_.arg("plain")) == DeserializationError::Ok) {
            action = doc["action"] | "";
            slot = doc["slot"] | 0;
            range = doc["range"] | 1;
        }
    } else {
        action = server_.arg("action");
        slot = server_.arg("slot").toInt();
        range = server_.arg("range").toInt();
    }

    if (action.isEmpty() || !hooks_.controlAction || !hooks_.controlAction(action.c_str(), slot, range)) {
        sendJson(400, "{\"ok\":false,\"error\":\"Gecersiz islem\"}");
        return;
    }
    sendJson(200, "{\"ok\":true}");
}

void WebPortal::handleSearch() {
    String query = server_.arg("q");
    query.trim();
    if (query.isEmpty()) {
        sendJson(200, "{\"hits\":[]}");
        return;
    }

    String json = "{\"hits\":[]}";
    if (hooks_.searchSymbols) {
        hooks_.searchSymbols(query.c_str(), json);
    }
    sendJson(200, json);
}

void WebPortal::handleDismissAlarm() {
    if (hooks_.dismissAlarm) {
        hooks_.dismissAlarm();
    }
    sendJson(200, "{\"ok\":true}");
}

void WebPortal::handleTestAudio() {
    uint8_t mode = 0;
    uint8_t dir = 1;
    uint8_t volume = DEFAULT_SOUND_VOLUME;

    if (server_.hasArg("plain") && !server_.arg("plain").isEmpty()) {
        JsonDocument doc;
        if (deserializeJson(doc, server_.arg("plain")) == DeserializationError::Ok) {
            mode = doc["mode"] | 0;
            dir = doc["dir"] | 1;
            volume = doc["volume"] | DEFAULT_SOUND_VOLUME;
        }
    }

    if (hooks_.testSound) {
        hooks_.testSound(mode, dir, volume);
    }
    sendJson(200, "{\"ok\":true}");
}
