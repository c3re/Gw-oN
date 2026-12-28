// Weboberfläche, wird aus dem Flash ausgeliefert.
#pragma once
#include <pgmspace.h>

static const char kPage[] PROGMEM = R"html(<!DOCTYPE html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Gw/oN</title><style>
:root{color-scheme:light dark;--bg:light-dark(#f3f4f1,#15171a);--card:light-dark(#fff,#1f2226);--fg:light-dark(#1b1e22,#eceef0);--dim:light-dark(#5b626b,#9aa3ad);--line:light-dark(#dcdfe3,#343940);--act:light-dark(#0b57a4,#7db8f5)}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.5 system-ui,sans-serif}
main{max-width:760px;margin:auto;padding:20px 16px 48px}h1{font-size:1.5rem;margin:0}h2{font-size:1.05rem;margin:28px 0 8px}
.top{display:flex;justify-content:space-between;align-items:baseline;gap:12px;flex-wrap:wrap}.dim{color:var(--dim)}
.big{display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-top:16px}.big>div{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:14px 16px}
.big b{display:block;font-size:3rem;line-height:1.1;font-variant-numeric:tabular-nums}
table{width:100%;border-collapse:collapse;background:var(--card);border:1px solid var(--line)}td,th{padding:7px 12px;text-align:left;border-bottom:1px solid var(--line);font-weight:400}
td:not(:first-child),th:not(:first-child){text-align:right;font-variant-numeric:tabular-nums}thead th{color:var(--dim);font-size:.875rem}
details{margin-top:28px;border-top:1px solid var(--line);padding-top:12px}summary{cursor:pointer;font-weight:600}
label{display:block;margin:12px 0 0}input{display:block;width:100%;font:inherit;padding:9px 10px;margin-top:3px;border:1px solid var(--dim);border-radius:7px;background:var(--card);color:inherit}
button{font:inherit;margin:14px 8px 0 0;padding:9px 16px;border:1px solid var(--act);border-radius:7px;background:none;color:var(--act);cursor:pointer}
button:disabled{opacity:.5}:focus-visible{outline:3px solid var(--act);outline-offset:2px}#msg{min-height:1.5em;margin-top:12px;font-weight:600}
</style></head><body><main>
<div class="top"><h1>Gw/oN</h1><span class="dim" id="phase">Verbinde …</span></div>
<div class="big"><div>Punkte<b id="score">–</b><span class="dim" id="round"></span></div>
<div>Highscore <span id="ini"></span><b id="high">–</b><span class="dim" id="sess"></span></div></div>
<h2>Statistik</h2><table><tbody id="sum"></tbody></table>
<h2>Mittlere Reaktionszeit</h2><table><tbody id="react"></tbody></table>
<h2>Farbtest <span class="dim" id="tn"></span></h2><table><thead><tr><th>Farbe</th><th>vorher</th><th>jetzt</th><th>falsch</th><th>zu spät</th></tr></thead><tbody id="trial"></tbody></table>
<h2>Letzte Spiele</h2><table><thead><tr><th>Zeit</th><th>Punkte</th><th>Reaktion</th><th>Ende</th></tr></thead><tbody id="recent"></tbody></table>
<details id="cfg"><summary>Einstellungen</summary>
<p class="dim" id="login">Anmeldung: Benutzer „admin“ mit dem Geräte-Kennwort.</p>
<form id="f"><label>WLAN-Name<input name="ssid" maxlength="32" required autocomplete="off"></label>
<label>WLAN-Kennwort<input name="wifiPass" type="password" maxlength="63" autocomplete="new-password"></label>
<label>MQTT-Broker (leer = aus)<input name="mqttHost" maxlength="64" autocomplete="off"></label>
<label>MQTT-Port<input name="mqttPort" type="number" min="1" max="65535" value="1883" required></label>
<label>MQTT-Topic<input name="mqttTopic" maxlength="64" value="gwon" required></label>
<label>MQTT-Benutzer<input name="mqttUser" maxlength="64" autocomplete="off"></label>
<label>MQTT-Kennwort<input name="mqttPass" type="password" maxlength="64" autocomplete="new-password"></label>
<button>Speichern und neu starten</button></form>
<h2>Firmware</h2><input type="file" id="fw" accept=".bin" aria-label="Firmware-Datei"><button id="up">Firmware aufspielen</button>
<h2>Löschen</h2><button data-reset="stats">Statistik löschen</button><button data-reset="highscore">Ewigen Highscore löschen</button>
<div id="msg" role="status"></div></details>
<p class="dim" id="sys"></p></main><script>
const $=i=>document.getElementById(i),H={'X-Gwon':'1'},ms=v=>v?v+' ms':'–';
const P={idle:'Pause',ready:'Gleich geht es los',playing:'Spiel läuft',over:'Spielende',initials:'Initialen-Eingabe'},R={wrong:'falscher Taster',timeout:'Zeit abgelaufen',won:'gewonnen'};
function rows(t,a){t.replaceChildren(...a.map(r=>{const e=document.createElement('tr');r.forEach((c,i)=>{const d=document.createElement(i?'td':'th');if(!i)d.scope='row';d.textContent=c;e.append(d)});return e}))}
function dur(s){const h=Math.floor(s/3600),m=Math.floor(s%3600/60);return h?h+' h '+m+' min':m?m+' min '+s%60+' s':s+' s'}
function say(t){$('msg').textContent=t}
async function poll(){try{const r=await fetch('/api/status',{signal:AbortSignal.timeout(4000)}),d=await r.json(),s=d.state,t=d.stats,y=d.system;
$('phase').textContent=P[s.phase];$('score').textContent=s.score;$('round').textContent=s.round?'Runde '+s.round:'';
$('high').textContent=s.highscore;$('ini').textContent=s.initials;$('sess').textContent='Seit dem Einschalten: '+s.session_high;
rows($('sum'),[['Spiele',t.games],['Punkte im Schnitt',t.avg_score.toLocaleString('de')],['Spielzeit',dur(t.play_seconds)],['Falscher Taster',t.ended.wrong],['Zeit abgelaufen',t.ended.timeout],['Gewonnen',t.ended.won]]);
const c=t.reaction_by_color,b=t.reaction_by_button;
rows($('react'),[['Gesamt',ms(t.avg_reaction_ms)],['Rot',ms(c.red)],['Blau',ms(c.blue)],['Gelb',ms(c.yellow)],['Grün',ms(c.green)],['Taster ganz links',ms(b[0])],['Taster Mitte links',ms(b[1])],['Taster Mitte rechts',ms(b[2])],['Taster ganz rechts',ms(b[3])]]);
const q=d.trial;$('tn').textContent=q.games+' von '+q.goal+' Spielen';
rows($('trial'),[['Rot','red'],['Blau','blue'],['Gelb','yellow'],['Grün','green']].map(([l,k])=>{const x=q.colors[k];return[l,ms(x.avg_ms_before),ms(x.avg_ms),x.wrong,x.timeouts]}));
rows($('recent'),d.recent.length?d.recent.map(g=>[g.ended_at?new Date(g.ended_at*1e3).toLocaleString('de',{dateStyle:'short',timeStyle:'short'}):'ohne Uhrzeit',g.score,ms(g.avg_reaction_ms),R[g.reason]]):[['Noch keine Spiele','','','']]);
$('login').hidden=y.setup;if(y.setup&&!$('cfg').dataset.o){$('cfg').dataset.o=1;$('cfg').open=true}
$('sys').textContent=(y.setup?'Einrichtungsmodus':'WLAN '+y.wifi_dbm+' dBm')+' · MQTT '+({off:'aus',connected:'verbunden',disconnected:'getrennt'})[y.mqtt]+' · läuft seit '+dur(y.uptime)+' · '+Math.round(y.free_heap/1024)+' KB frei · Version '+y.build;
}catch(e){$('phase').textContent='Keine Verbindung'}setTimeout(poll,1000)}
async function send(u,b){const r=await fetch(u,{method:'POST',headers:H,body:b}),t=await r.text();say(r.ok?t:'Fehler: '+(r.status==401?'Anmeldung nötig':t));return r.ok}
$('cfg').ontoggle=async()=>{if(!$('cfg').open)return;const r=await fetch('/api/config',{headers:H});if(!r.ok)return say('Anmeldung nötig');const c=await r.json(),f=$('f').elements;
for(const k of['ssid','mqttHost','mqttPort','mqttTopic','mqttUser'])f[k].value=c[k];f.wifiPass.placeholder=c.wifiPassSet?'unverändert':'';f.mqttPass.placeholder=c.mqttPassSet?'unverändert':''};
$('f').onsubmit=e=>{e.preventDefault();send('/api/config',new URLSearchParams(new FormData($('f')))).catch(()=>say('Keine Verbindung'))};
$('up').onclick=async()=>{const x=$('fw').files[0];if(!x)return say('Bitte zuerst eine Datei wählen');const d=new FormData();d.append('firmware',x);$('up').disabled=true;say('Wird aufgespielt …');try{await fetch('/api/config',{headers:H});await send('/api/update',d)}catch(e){say('Verbindung abgebrochen')}$('up').disabled=false};
document.querySelectorAll('[data-reset]').forEach(b=>{const t=b.textContent;b.onclick=()=>{if(!b.dataset.sure){b.dataset.sure=1;b.textContent='Wirklich löschen?';setTimeout(()=>{delete b.dataset.sure;b.textContent=t},4000);return}send('/api/reset',new URLSearchParams({what:b.dataset.reset})).catch(()=>say('Keine Verbindung'))}});
poll()</script></body></html>)html";
