#pragma once
// Setup portal page: one inline document, no external assets. Untrusted strings (SSIDs,
// site titles, light names, server messages) are inserted with textContent / .value only.
#include <pgmspace.h>

namespace portal {

static const char kPage[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang=en><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1">
<title>Plejd Bridge</title>
<style>
body{font:17px -apple-system,system-ui,sans-serif;margin:0 auto;padding:12px 16px;max-width:460px;background:#f2f2f7;color:#111}
h1{font-size:23px;margin:8px 0}
.c{background:#fff;border-radius:12px;padding:14px 16px;margin:12px 0}
label{display:block;margin:12px 0 4px;font-weight:600}
input,select,button{width:100%;box-sizing:border-box;font-size:17px;padding:12px;border:1px solid #bbb;border-radius:9px;background:#fff;color:#111}
button{background:#007a5a;color:#fff;border:0;font-weight:600;margin-top:14px}
button:disabled{opacity:.45}
a{color:#06c}.m{color:#555}.e{color:#c00;font-weight:600}
#code{font:700 38px ui-monospace,Menlo,monospace;text-align:center;letter-spacing:3px;margin:6px 0}
ul{padding-left:20px;margin:6px 0}li{margin:3px 0}
.r{display:flex;align-items:center;gap:10px;margin:10px 0;font-weight:400}.r input{width:auto}
</style></head><body>
<h1 id=t>Plejd Bridge setup</h1>
<p id=fb class=m hidden>The bridge cannot reach its Wi-Fi. Choose the network again below, or just wait: it keeps trying the old one.</p>
<div id=f>
<div class=c><b>Wi-Fi</b>
<label for=net>Network</label><select id=net></select>
<input id=ssid hidden placeholder="Network name" autocapitalize=none autocorrect=off spellcheck=false style="margin-top:8px">
<p><a href=# id=rs>Search again</a></p>
<label for=wp>Wi-Fi password</label><input id=wp type=password autocomplete=off>
</div>
<div class=c id=pl><b>Plejd account</b>
<label for=em>E-mail</label><input id=em type=email autocapitalize=none autocorrect=off>
<label for=pp>Password</label><input id=pp type=password autocomplete=off>
<p class=m>Used once to read your lights. It is not stored.</p>
</div>
<label class=r><input type=checkbox id=sh>Show passwords</label>
<button id=go>Connect</button>
</div>
<div class=c id=sc hidden><b>Choose your home</b><div id=sl></div><button id=sgo>Continue</button></div>
<p id=msg class=m></p>
<div class=c id=res hidden>
<div id=lw><b>Found <span id=lc></span> lights</b><ul id=ll></ul>
<p>Your HomeKit code &mdash; write it down:</p><div id=code></div></div>
<p id=ok class=m></p>
<label class=r id=cw><input type=checkbox id=cb>I've written down the HomeKit code</label>
<button id=sv>Save and restart</button>
</div>
<div class=c id=fin hidden><b>Saved.</b><p id=fint></p></div>
<script>
var $=function(i){return document.getElementById(i)},V='full',AP='the bridge hotspot',lastOk=0,tm=0,busy=0;
function msg(t,e){var m=$('msg');m.textContent=t||'';m.className=e?'e':'m'}
function req(p,b){var c=new AbortController();setTimeout(function(){c.abort()},b?10000:8000);
 return fetch(p,b?{method:'POST',body:new URLSearchParams(b),signal:c.signal}:{cache:'no-store',signal:c.signal})}
function opt(s,v,t){var o=document.createElement('option');o.value=v;o.textContent=t;s.appendChild(o)}
function other(){$('ssid').hidden=$('net').value!==''}
function scan(){var s=$('net');s.textContent='';opt(s,'-','Searching...');
 req('/scan').then(function(r){if(!r.ok)throw 0;return r.json()}).then(function(a){s.textContent='';
  a.forEach(function(n){opt(s,n.ssid,n.ssid+(n.rssi>-60?'':n.rssi>-75?'  (weak)':'  (very weak)'))});
  opt(s,'','Other network...');other()}).catch(function(){s.textContent='';opt(s,'','Type the network name');other()})}
function ssid(){var v=$('net').value;return v===''?$('ssid').value:(v==='-'?'':v)}
function fail(t){busy=0;msg(t,1);$('go').disabled=false;$('sgo').disabled=false}
function connect(site){var s=ssid(),p=$('wp').value,b={ssid:s,pass:p};
 if(!s)return fail('Choose or type a Wi-Fi network.');
 if(p.length&&p.length<8)return fail('A Wi-Fi password has at least 8 characters.');
 if(V=='full'){b.email=$('em').value.trim();b.password=$('pp').value;
  if(!b.email||!b.password)return fail('Enter your Plejd e-mail and password.');if(site)b.siteId=site}
 $('go').disabled=true;$('sgo').disabled=true;$('sc').hidden=true;msg('Starting...');
 req('/connect',b).then(function(r){if(r.status==202){busy=1;lastOk=Date.now();poll()}else r.text().then(fail)})
  .catch(function(){fail('Could not reach the bridge. Is this phone still on '+AP+'?')})}
function poll(){clearTimeout(tm);req('/status').then(function(r){return r.json()}).then(function(s){lastOk=Date.now();show(s)})
 .catch(function(){if(Date.now()-lastOk>60000)msg('Lost contact with the bridge. Make sure this phone is on '+AP+', then reload this page.',1);tm=setTimeout(poll,2000)})}
var W={joining:'Joining Wi-Fi... (your phone may briefly drop off the hotspot)',login:'Signing in to Plejd...',fetching:'Reading your lights...'};
function show(s){V=s.variant;AP=s.ap;$('pl').hidden=V!='full';$('fb').hidden=V!='wififb';if(V!='full')$('t').textContent='Change Wi-Fi';
 if(W[s.state]){busy=1;msg(W[s.state]);$('go').disabled=true;tm=setTimeout(poll,1500);return}
 busy=0;$('go').disabled=false;$('sgo').disabled=false;
 if(s.state=='error')return msg(s.message,1);
 if(s.state=='choose_site'){msg($('pp').value?'':'Enter your Plejd password above again, then press Continue.');var l=$('sl');l.textContent='';s.sites.forEach(function(x,i){
  var r=document.createElement('label'),c=document.createElement('input');r.className='r';c.type='radio';c.name='site';c.value=x.id;c.checked=!i;
  r.appendChild(c);r.appendChild(document.createTextNode(x.title||x.id));l.appendChild(r)});$('sc').hidden=false;return}
 if(s.state=='done'){msg('');$('f').hidden=true;$('res').hidden=false;$('lw').hidden=V!='full';$('cw').hidden=V!='full';sync();
  if(V=='full'){$('lc').textContent=s.lights.length;var u=$('ll');u.textContent='';s.lights.forEach(function(x){
   var li=document.createElement('li');li.textContent=x.name+(x.dimmable?' (dimmer)':' (on/off)');u.appendChild(li)});
   $('code').textContent=s.setupCode;$('ok').textContent=s.siteName?'Home: '+s.siteName:''}
  else $('ok').textContent='Connected to '+s.ssid+'.'}}
function sync(){$('sv').disabled=V=='full'&&!$('cb').checked}
$('cb').onchange=sync;
$('net').onchange=other;$('rs').onclick=function(e){e.preventDefault();if(!busy)scan()};
$('sh').onchange=function(){var t=this.checked?'text':'password';$('wp').type=t;$('pp').type=t};
$('go').onclick=function(){connect()};
$('sgo').onclick=function(){var c=document.querySelector('input[name=site]:checked');if(c)connect(c.value)};
$('sv').onclick=function(){$('sv').disabled=true;req('/save',{}).then(function(r){if(!r.ok)return r.text().then(function(t){throw t})
 $('res').hidden=true;$('fin').hidden=false;msg('');
 $('fint').textContent=V=='full'?'The bridge is restarting. In the Home app tap + then Add Accessory and enter the code '+$('code').textContent+'.':'The bridge is restarting and will join the new Wi-Fi.'})
 .catch(function(t){sync();msg(typeof t=='string'&&t?t:'No answer from the bridge. If its hotspot is gone, it saved and restarted; otherwise try again.',1)})};
req('/status').then(function(r){return r.json()}).then(function(s){lastOk=Date.now();show(s);scan()}).catch(scan);
setInterval(function(){if(document.visibilityState==='visible'&&!busy)req('/status').catch(function(){})},25000);
</script></body></html>)HTML";

}  // namespace portal
