#pragma once
#include <Arduino.h>

static const char SETUP_HTML[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="it"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Configura Epilan Scanner</title>
<style>:root{color-scheme:light dark}body{font:16px/1.5 system-ui,sans-serif;max-width:420px;margin:32px auto;padding:0 20px}
label{display:block;font-weight:600;margin-top:16px}input,button{font:inherit;width:100%;box-sizing:border-box;padding:11px;margin-top:5px}button{margin-top:24px}</style></head>
<body><h1>Configura Epilan Scanner</h1><form method="post" action="/save">
<label for="s">Rete Wi-Fi (2,4 GHz)</label><input id="s" name="ssid" list="l" required maxlength="32" autocomplete="off"><datalist id="l">%OPTIONS%</datalist>
<label for="p">Password del Wi-Fi</label><input id="p" name="pass" type="password" maxlength="63">
<label for="a">Password dello scanner (facoltativa)</label><input id="a" name="app" type="password" minlength="8" maxlength="63" autocomplete="new-password">
<p>Protegge la pagina dello scanner. Se la lasci vuota resta quella attuale, all'inizio <b>epinet-scanner</b>: è pubblica, meglio sceglierne una tua di almeno 8 caratteri.</p>
<button>Salva e riavvia</button></form></body></html>)HTML";

static const char LOGIN_HTML[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="it"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Epilan Scanner</title><link rel="icon" href="data:,">
<style>:root{color-scheme:light dark}body{font:16px/1.5 system-ui,sans-serif;max-width:340px;margin:18vh auto 0;padding:0 20px}
label{display:block;font-weight:600}input,button{font:inherit;width:100%;box-sizing:border-box;padding:11px;margin-top:8px}#e{color:light-dark(#b3261e,#ff8a80)}</style></head>
<body><h1>Epilan Scanner</h1><form method="post" action="/login"><label for="p">Password dello scanner</label>
<input id="p" name="password" type="password" required autofocus autocomplete="current-password"><button>Entra</button></form>
<p id="e" role="alert"></p><script>if(location.search==='?errore')document.getElementById('e').textContent='Password errata, riprova.'</script></body></html>)HTML";

static const char APP_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="it"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Epilan Scanner</title><link rel="icon" href="data:,">
<style>
:root{color-scheme:light dark;--bg:light-dark(#eef2f3,#10181b);--card:light-dark(#fff,#182327);--line:light-dark(#d5dee1,#2b3a40);
--text:light-dark(#15242a,#e4edef);--muted:light-dark(#586b73,#94a7ae);--accent:light-dark(#00697a,#4fc3d4);--ona:light-dark(#fff,#06252b);
--sel:light-dark(#dcf0f3,#1d3a41);--on:light-dark(#1b8a4b,#4ccb82);--err:light-dark(#b3261e,#ff8a80)}
*{box-sizing:border-box}[hidden]{display:none!important}
body{margin:0 auto;max-width:1000px;padding:18px;background:var(--bg);color:var(--text);font:15px/1.45 "Segoe UI",system-ui,sans-serif}
header{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin-bottom:14px}h1{font-size:21px;margin:0}
#sum{color:var(--muted);margin:0 auto 0 0}
button,input{font:inherit;color:inherit;border:1px solid var(--line);border-radius:7px;background:var(--card);padding:8px 13px;min-height:42px}
button{cursor:pointer;font-weight:600}button:disabled{opacity:.55;cursor:default}
.pri{background:var(--accent);color:var(--ona);border-color:var(--accent)}:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
progress{width:100%;height:6px;accent-color:var(--accent);display:block;margin:8px 0}#msg{color:var(--err)}
main{display:grid;grid-template-columns:minmax(0,1fr) 370px;gap:16px;align-items:start}
.card{background:var(--card);border:1px solid var(--line);border-radius:10px;overflow:hidden}aside{padding:16px}
#rows>div{display:flex;align-items:center;border-top:1px solid var(--line)}#rows button{flex:1;min-width:0;display:grid;grid-template-columns:auto 1fr;gap:2px 10px;border:0;border-radius:0;text-align:left;align-items:center;font-weight:400;background:none;outline-offset:-2px}#rows .ip{padding:14px}
#rows .sel{background:var(--sel)}#rows .n{overflow-wrap:anywhere;font-weight:600}
.mono{font-family:Consolas,Menlo,monospace;font-size:14px}.mut{color:var(--muted);font-size:13px}
.dot{width:9px;height:9px;border-radius:50%;background:var(--on)}.off .dot{background:none;box-shadow:inset 0 0 0 2px var(--muted)}.off{color:var(--muted)}
.empty{padding:36px 18px;text-align:center;color:var(--muted);margin:0}h2{margin:0 0 4px;font-size:19px;overflow-wrap:anywhere}h3{margin:20px 0 8px;font-size:15px}
label{display:block;font-weight:600;margin:14px 0 5px}.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center}.row input{flex:1;min-width:0}
#ports{list-style:none;padding:0;margin:10px 0 0}#ports li{display:grid;grid-template-columns:56px 1fr;gap:10px;padding:9px 0;border-top:1px solid var(--line)}
a{color:var(--accent);overflow-wrap:anywhere}
@media(max-width:800px){main{grid-template-columns:minmax(0,1fr)}}
</style></head><body>
<header><h1>Epilan Scanner</h1><p id="sum"></p><button id="scan" class="pri">Scansiona rete</button></header>
<p id="msg" role="alert" hidden></p><progress id="bar" aria-label="Avanzamento scansione" hidden></progress>
<main><section class="card" aria-label="Dispositivi"><div id="rows"></div><p id="empty" class="empty"></p></section>
<aside class="card" aria-label="Dettagli"><p id="none" class="empty">Seleziona un dispositivo per dargli un nome o controllarne le porte.</p>
<div id="det" hidden><h2 id="t"></h2><div id="ids" class="mono mut"></div>
<form id="nf"><label for="name">Nome del dispositivo</label><div class="row"><input id="name" maxlength="30" autocomplete="off" placeholder="Es. Stampante ufficio"><button>Salva</button></div><p id="nh" class="mut" role="status"></p></form>
<h3>Porte</h3><div id="pc"><button id="pCommon"></button>
<form id="rf"><label for="from">Oppure un intervallo</label><div class="row"><input id="from" type="number" min="1" max="65535" value="1" required aria-label="Prima porta"><span>-</span><input id="to" type="number" min="1" max="65535" value="1024" required aria-label="Ultima porta"><button>Controlla</button></div></form></div>
<button id="stop" hidden>Interrompi</button><p id="ph" class="mut" role="status"></p><progress id="pb" aria-label="Avanzamento porte" hidden></progress><ul id="ports"></ul></div></aside></main>
<script>
const $=i=>document.getElementById(i);let S=null,sel='',timer=null;
const el=(t,p={},...c)=>{const e=Object.assign(document.createElement(t),p);e.append(...c);return e};
const err=t=>{$('msg').textContent=t;$('msg').hidden=!t};
async function call(url,body){
  clearTimeout(timer);let ok=false;
  try{
    const q='?sel='+encodeURIComponent(sel);
    const r=await fetch(url+q,body&&{method:'POST',body:new URLSearchParams(body)});
    if(r.status===401){location.href='/';return false}
    const d=await r.json();if(!r.ok)throw new Error(d.error);
    S=d;err(S.job.error);render();ok=true;
  }catch(e){err(e instanceof TypeError?'Lo scanner non risponde. Riprovo…':e.message);if(e instanceof TypeError&&!body)timer=setTimeout(()=>call('/api/state'),3000)}
  if(S&&S.job.running){clearTimeout(timer);timer=setTimeout(()=>call('/api/state'),1000)}
  return ok;
}
// Senza una porta scelta, l'IP apre la porta 80.
const ipLink=h=>h.ip?el('a',{className:'mono ip',href:'http://'+h.ip+'/',textContent:h.ip,target:'_blank',rel:'noopener noreferrer'}):el('span',{className:'mono mut ip',textContent:'IP non noto'});
function render(){
  const j=S.job,scanning=j.running&&j.type==='scan',on=S.hosts.filter(h=>h.online).length;
  $('sum').textContent=S.hosts.length?`${on} online, ${S.hosts.length-on} offline`:'';
  $('scan').disabled=j.running;$('scan').textContent=scanning?'Scansione in corso…':'Scansiona rete';
  $('bar').hidden=!scanning;$('bar').max=j.total;$('bar').value=j.done;
  const f=document.activeElement?.dataset?.key;
  $('rows').replaceChildren(...S.hosts.map(h=>{
    const b=el('button',{type:'button'},el('span',{className:'dot',title:h.online?'Online':'Offline'}),
      el('span',{className:'n',textContent:h.name||(h.mac===S.self?'Questo scanner':'Senza nome')}),
      el('span'),el('span',{className:'mono mut',textContent:h.mac}));
    b.dataset.key=h.key;return el('div',{className:(h.online?'':'off')+(h.key===sel?' sel':'')},b,ipLink(h))}));
  if(f)[...$('rows').querySelectorAll('button')].find(b=>b.dataset.key===f)?.focus();
  $('empty').hidden=!!S.hosts.length;$('empty').textContent=scanning?'Cerco i dispositivi, serve circa mezzo minuto…':'Nessun dispositivo: premi "Scansiona rete".';
  const h=S.hosts.find(x=>x.key===sel);$('det').hidden=!h;$('none').hidden=!!h;if(!h)return;
  $('t').textContent=h.name||(h.mac===S.self?'Questo scanner':'Dispositivo senza nome');$('ids').replaceChildren(ipLink(h),' · '+h.mac);
  const mine=j.running&&j.type==='ports'&&j.key===h.key,ports=h.ports||[];
  $('pCommon').textContent=`Controlla le più comuni (${S.common})`;$('pc').hidden=mine;$('stop').hidden=$('pb').hidden=!mine;
  $('pc').querySelectorAll('button').forEach(b=>b.disabled=j.running||!h.ip||h.mac===S.self);$('pb').max=j.total;$('pb').value=j.done;
  $('ph').textContent=mine?(j.done<j.total?`${j.done} di ${j.total} controllate`:'Riconosco i servizi…'):j.running?'Attendi la fine della scansione in corso.'
    :h.portsDone?(ports.length?`${ports.length} aperte`:'Nessuna porta aperta')+(j.cancel&&j.key===h.key?' (scansione interrotta)':''):'';
  const sig=h.key+JSON.stringify(ports);if($('ports').dataset.sig===sig)return;$('ports').dataset.sig=sig;
  $('ports').replaceChildren(...ports.map(p=>{
    const i=el('div',{},el('div',{textContent:p.title||p.service||'Servizio sconosciuto'}));
    if(p.scheme){const std=p.port===(p.scheme==='http'?80:443),u=`${p.scheme}://${h.ip}${std?'':':'+p.port}/`;
      i.append(el('a',{href:u,textContent:u,target:'_blank',rel:'noopener noreferrer'}));
      if(p.silent)i.append(el('div',{className:'mut',textContent:'Porta aperta, ma la pagina non ha risposto'}))}
    return el('li',{},el('span',{className:'mono',textContent:p.port}),i)}));
}
$('rows').onclick=e=>{const b=e.target.closest('button');if(!b)return;sel=b.dataset.key;
  $('name').value=S.hosts.find(h=>h.key===sel).name;$('nh').textContent='Resta associato al MAC, anche se l\'IP cambia.';call('/api/state');
  if(matchMedia('(max-width:800px)').matches){render();$('det').scrollIntoView({behavior:'smooth'})}};
$('scan').onclick=()=>call('/api/scan',{});
$('nf').onsubmit=async e=>{e.preventDefault();if(await call('/api/name',{key:sel,name:$('name').value}))$('nh').textContent=$('name').value.trim()?'Nome salvato.':'Nome rimosso.'};
$('pCommon').onclick=()=>call('/api/ports',{key:sel,mode:'common'});
$('rf').onsubmit=e=>{e.preventDefault();call('/api/ports',{key:sel,mode:'range',from:$('from').value,to:$('to').value})};
$('stop').onclick=()=>call('/api/stop',{});
call('/api/state');
</script></body></html>)HTML";
