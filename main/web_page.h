#pragma once

// Morceaux de la page de réglage, envoyés l'un après l'autre : la page entière n'a jamais à tenir
// en RAM. Tout est intégré, car le Wi-Fi de réglage n'a pas d'accès à Internet.

#define PAGE_HEAD \
    "<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\">" \
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">" \
    "<meta name=\"color-scheme\" content=\"dark\"><title>Nova</title><style>" \
    "*{box-sizing:border-box}" \
    "body{margin:0;padding:24px 16px 48px;font:16px/1.45 system-ui,-apple-system,sans-serif;color:#eaf2ff;" \
    "background:radial-gradient(120% 80% at 50% 0,#17315c 0,#0a1122 60%) #0a1122;min-height:100vh}" \
    "main{max-width:440px;margin:0 auto}" \
    "header{text-align:center;margin-bottom:24px}" \
    ".face{display:inline-flex;gap:12px;align-items:center;justify-content:center;width:88px;height:88px;" \
    "border-radius:50%;background:#132748;box-shadow:0 0 40px #2f7bff55}" \
    ".face i{width:18px;height:28px;border-radius:50%;background:#8fd3ff;box-shadow:0 0 12px #8fd3ff;" \
    "animation:blink 4s infinite}" \
    "@keyframes blink{0%,94%,100%{transform:scaleY(1)}97%{transform:scaleY(.1)}}" \
    "h1{margin:12px 0 0;font-size:28px;letter-spacing:.04em}" \
    "h2{margin:0 0 14px;font-size:13px;letter-spacing:.12em;text-transform:uppercase;color:#8fb4e8}" \
    "header p{margin:4px 0 0;color:#9db0d0}" \
    "section{background:#ffffff0d;border:1px solid #ffffff17;border-radius:20px;padding:18px;margin-bottom:16px}" \
    "label{display:block;margin-bottom:14px;font-size:14px;color:#b9c9e6}" \
    "input,select{display:block;width:100%;margin-top:6px;padding:12px 14px;font:inherit;color:#eaf2ff;" \
    "background:#0c1830;border:1px solid #2a426b;border-radius:12px}" \
    "input:focus,select:focus,button:focus-visible{outline:2px solid #5aa9ff;outline-offset:2px}" \
    "button{width:100%;padding:13px;font:inherit;font-weight:600;color:#04101f;cursor:pointer;border:0;" \
    "border-radius:12px;background:linear-gradient(135deg,#8fd3ff,#5a9bff)}" \
    "button:active{transform:scale(.97)}" \
    ".grid{display:grid;grid-template-columns:repeat(3,1fr);gap:10px}" \
    ".grid button{display:flex;flex-direction:column;align-items:center;gap:4px;padding:12px 4px;font-size:13px;" \
    "font-weight:500;color:#eaf2ff;background:#13264a;border:1px solid #2a426b}" \
    ".grid button span{font-size:28px}" \
    ".grid button.on{background:#2b5cab;border-color:#8fd3ff}" \
    "#chat{display:flex;gap:8px}#chat input{margin:0;flex:1;min-width:0}#chat button{width:auto;padding:0 18px}" \
    "#log{list-style:none;margin:0;padding:0;max-height:220px;overflow-y:auto}" \
    "#log li{width:fit-content;max-width:85%;margin:0 0 8px auto;padding:9px 13px;background:#2b5cab;" \
    "border-radius:16px 16px 4px 16px;overflow-wrap:anywhere}" \
    ".line{display:flex;gap:8px;margin-top:8px}.line input{margin:0;flex:1;min-width:0}.line button{width:130px}" \
    ".check{display:flex;gap:10px;align-items:center;margin:12px 0 0}.check input{width:auto;margin:0}" \
    "#list,#nets{list-style:none;margin:0;padding:0}#nets{margin-bottom:8px}" \
    "#list li,#nets li{display:flex;justify-content:space-between;align-items:center;gap:10px;padding:6px 0;" \
    "border-bottom:1px solid #ffffff17;font-variant-numeric:tabular-nums}" \
    "#list span,#nets span{overflow-wrap:anywhere;min-width:0}" \
    "#list button,#nets button{width:auto;padding:6px 12px;font-size:13px}#stop{margin-bottom:10px}" \
    ".row{display:grid;grid-template-columns:1fr 1fr;gap:10px}" \
    "#voice[data-on=\"0\"]{color:#eaf2ff;background:#3a2433;border:1px solid #6b3446}" \
    "nav{position:sticky;top:0;z-index:1;display:grid;grid-template-columns:repeat(5,1fr);gap:4px;" \
    "padding:6px;margin-bottom:16px;background:#0e1a33f2;border:1px solid #ffffff17;border-radius:16px}" \
    "nav button{display:flex;flex-direction:column;align-items:center;padding:8px 2px;font-size:12px;" \
    "color:#9db0d0;background:transparent}nav button span{font-size:20px}" \
    "nav button[aria-selected=true]{color:#04101f;background:linear-gradient(135deg,#8fd3ff,#5a9bff)}" \
    ".tab{display:none}.tab.on{display:block}" \
    "progress{width:100%;margin-top:12px}" \
    "#off{margin:0 0 12px;padding:10px;text-align:center;border-radius:12px;background:#3a2433;border:1px solid #6b3446}" \
    "#notes{margin:0 0 10px;max-height:160px;overflow-y:auto;white-space:pre-wrap;overflow-wrap:anywhere;" \
    "font-size:14px;color:#b9c9e6}#getnew{margin-bottom:10px}#chk{margin-bottom:18px;color:#eaf2ff;background:#13264a;" \
    "border:1px solid #2a426b}nav button.new span::after{content:'●';font-size:10px;color:#ffd166;vertical-align:top}" \
    ".ghost{color:#ff9b9b;background:transparent;border:1px solid #6b3446}" \
    ".hint{margin:10px 0 0;min-height:1.45em;font-size:14px;color:#9db0d0;text-align:center}" \
    "</style></head><body><main><header><div class=\"face\"><i></i><i></i></div><h1>Nova</h1>"

#define PAGE_TAIL "</main></body></html>"

#define EMOTION_BUTTON(name, icon, label) \
    "<button type=\"button\" data-e=\"" name "\"><span>" icon "</span>" label "</button>"

#define TAB_BUTTON(id, icon, label) \
    "<button type=\"button\" role=\"tab\" data-t=\"" id "\"><span>" icon "</span>" label "</button>"

#define PAGE_CONTROLS(on, label) \
    "<p>Assistant de bureau</p></header><p id=\"off\" role=\"alert\" hidden>Nova ne répond pas. Nouvel essai…</p>" \
    "<nav role=\"tablist\">" \
    TAB_BUTTON("home", "💬", "Nova") \
    TAB_BUTTON("alarms", "⏰", "Rappels") \
    TAB_BUTTON("moods", "🎭", "Émotions") \
    TAB_BUTTON("params", "🎚️", "Paramètres") \
    TAB_BUTTON("setup", "⚙️", "Réglages") \
    "</nav><div class=\"tab\" id=\"home\"><section><h2>Contrôles</h2><div class=\"row\">" \
    "<button type=\"button\" id=\"voice\" data-on=\"" on "\">" label "</button>" \
    "<button type=\"button\" id=\"sleep\">Mettre en veille</button></div>" \
    "<p class=\"hint\" id=\"ctl\" role=\"status\">Sans « Hey Nova », maintiens l'écran pour parler.</p></section>"

#define PAGE_EMOTIONS \
    "<section><h2>Discuter</h2><ul id=\"log\"></ul><form id=\"chat\">" \
    "<input id=\"q\" maxlength=\"200\" autocomplete=\"off\" enterkeyhint=\"send\" placeholder=\"Écris ta question\" " \
    "aria-label=\"Ta question\"><button type=\"submit\">Envoyer</button></form>" \
    "<p class=\"hint\" id=\"said\" role=\"status\">Nova répond à voix haute.</p></section></div>" \
    "<div class=\"tab\" id=\"alarms\"><section><h2>Minuteurs et alarmes</h2>" \
    "<button type=\"button\" id=\"stop\" class=\"ghost\" hidden>Arrêter la sonnerie</button><ul id=\"list\"></ul>" \
    "<input id=\"note\" maxlength=\"60\" autocomplete=\"off\" placeholder=\"Rappel à dire (facultatif)\" " \
    "aria-label=\"Texte du rappel\">" \
    "<form id=\"timer\" class=\"line\"><input name=\"minutes\" type=\"number\" min=\"1\" max=\"1440\" required " \
    "inputmode=\"numeric\" placeholder=\"Minutes\" aria-label=\"Durée en minutes\"><button type=\"submit\">Minuteur</button></form>" \
    "<form id=\"alarm\" class=\"line\"><input name=\"time\" type=\"time\" required aria-label=\"Heure de l'alarme\">" \
    "<button type=\"submit\">Alarme</button></form>" \
    "<label class=\"check\"><input type=\"checkbox\" id=\"daily\">Répéter l'alarme chaque jour</label>" \
    "<label class=\"check\"><input type=\"checkbox\" id=\"bulletin\">Réveil avec météo et actualités</label>" \
    "<p class=\"hint\" id=\"rem\" role=\"status\"></p></section></div>" \
    "<div class=\"tab\" id=\"moods\"><section><h2>Émotions</h2><div class=\"grid\" id=\"emotions\">" \
    EMOTION_BUTTON("happy", "😊", "Joie") \
    EMOTION_BUTTON("sad", "😢", "Tristesse") \
    EMOTION_BUTTON("surprised", "😮", "Surprise") \
    EMOTION_BUTTON("angry", "😠", "Colère") \
    EMOTION_BUTTON("sleepy", "😴", "Sommeil") \
    EMOTION_BUTTON("confused", "😕", "Confusion") \
    EMOTION_BUTTON("love", "😍", "Cœurs") \
    EMOTION_BUTTON("dizzy", "😵‍💫", "Vertige") \
    EMOTION_BUTTON("sulk", "😒", "Boudeur") \
    EMOTION_BUTTON("upside", "🙃", "Tête en bas") \
    EMOTION_BUTTON("yawn", "🥱", "Bâillement") \
    EMOTION_BUTTON("wink", "😉", "Clin d'œil") \
    "</div><p class=\"hint\" id=\"msg\" role=\"status\">Touche un bouton, Nova réagit.</p>"

// Le bloc du thème s'insère ici, dans l'onglet Émotions ; il commence par fermer la section ci-dessus.
#define PAGE_SETUP \
    "</section></div>" \
    "<div class=\"tab\" id=\"setup\"><section><h2>Météo du réveil</h2>" \
    "<form id=\"town\" class=\"line\"><input name=\"city\" maxlength=\"40\" placeholder=\"Ville pour la météo\" " \
    "aria-label=\"Ville pour la météo\"><button type=\"submit\">Enregistrer</button></form>" \
    "<p class=\"hint\" id=\"place\" role=\"status\"></p></section>" \
    "<section><h2>Réseaux connus</h2><ul id=\"nets\"></ul>" \
    "<form id=\"addnet\"><input name=\"ssid\" maxlength=\"32\" required placeholder=\"Nom du réseau\" " \
    "aria-label=\"Nom du réseau à ajouter\"><input name=\"pass\" type=\"password\" maxlength=\"64\" " \
    "placeholder=\"Mot de passe\" aria-label=\"Mot de passe du réseau\" style=\"margin:8px 0\">" \
    "<button type=\"submit\">Ajouter pour plus tard</button></form>" \
    "<p class=\"hint\" id=\"netmsg\" role=\"status\"></p></section>" \
    "<section><h2>Assistant Hermes</h2><form id=\"hermes\">" \
    "<label>Adresse<input name=\"url\" maxlength=\"128\" autocomplete=\"off\" placeholder=\"nova.exemple.fr\"></label>" \
    "<label>Clé de l'API Hermes<input name=\"key\" type=\"password\" maxlength=\"128\" " \
    "autocomplete=\"new-password\" placeholder=\"Vide : garder la valeur\"></label>" \
    "<label>Cloudflare Access : Client ID<input name=\"cid\" maxlength=\"64\" autocomplete=\"off\" " \
    "placeholder=\"Vide : garder la valeur\"></label>" \
    "<label>Cloudflare Access : Client Secret<input name=\"secret\" type=\"password\" maxlength=\"128\" " \
    "autocomplete=\"new-password\" placeholder=\"Vide : garder la valeur\"></label>" \
    "<button type=\"submit\">Enregistrer</button>" \
    "<button type=\"button\" id=\"hclear\" class=\"ghost\" style=\"margin-top:10px\">Retirer Hermes</button></form>" \
    "<p class=\"hint\" id=\"hmsg\" role=\"status\"></p></section>" \
    "<section><h2>Se connecter et clé Gemini</h2><form method=\"post\" action=\"/save\">"

// Le formulaire « Oublier » suit ces morceaux : le champ caché du code s'insère entre les deux.
#define PAGE_FIELDS \
    "<label>Nom, si absent de la liste<input name=\"ssid_manual\" maxlength=\"32\"></label>" \
    "<label>Mot de passe<input name=\"pass\" type=\"password\" maxlength=\"64\"></label>" \
    "<label>Clé Google AI Studio pour Gemini<input name=\"gkey\" type=\"password\" maxlength=\"256\" " \
    "placeholder=\"Vide : garder la clé actuelle\"></label>" \
    "<button type=\"submit\">Enregistrer</button></form></section>" \
    "<form method=\"post\" action=\"/forget\" onsubmit=\"return confirm('Oublier tous les réseaux Wi-Fi ?')\">"

// Le formulaire du mot de passe suit « Oublier » ; le champ caché du code s'insère dans chacun.
#define PAGE_ACCESS \
    "<button type=\"submit\" class=\"ghost\">Oublier tous les réseaux</button></form>" \
    "<section style=\"margin-top:16px\"><h2>Accès</h2><form method=\"post\" action=\"/password\">" \
    "<label>Nouveau mot de passe de cette page<input name=\"newpass\" type=\"password\" minlength=\"8\" " \
    "maxlength=\"32\" autocomplete=\"new-password\" placeholder=\"8 caractères au moins\"></label>" \
    "<button type=\"submit\">Définir</button>" \
    "<button type=\"submit\" name=\"reset\" value=\"1\" formnovalidate class=\"ghost\" style=\"margin-top:10px\">" \
    "Revenir au code de l'écran</button>"

// Le code vient du champ caché ; il n'existe pas sur le Wi-Fi de réglage.
// La version installée s'insère entre ces deux morceaux.
#define PAGE_UPDATE \
    "</form></section><section><h2>Mise à jour</h2><p class=\"hint\" style=\"margin:0 0 12px\">Version installée : "

#define PAGE_UPDATE_FILE \
    "</p><p class=\"hint\" id=\"newmsg\" role=\"status\" style=\"margin:0 0 10px\"></p><div id=\"notes\" hidden></div>" \
    "<button type=\"button\" id=\"getnew\" hidden></button>" \
    "<button type=\"button\" id=\"chk\">Rechercher une mise à jour</button>" \
    "<form id=\"update\"><label>Fichier nova_dot.bin<input type=\"file\" name=\"bin\" accept=\".bin\" required></label>" \
    "<button type=\"submit\">Installer</button></form>" \
    "<progress id=\"bar\" max=\"100\" value=\"0\" hidden></progress>" \
    "<p class=\"hint\" id=\"upmsg\" role=\"status\">La carte redémarre ensuite toute seule.</p>"

// L'option choisie porte « selected ». La section reste ouverte : PAGE_SETUP la ferme.
#define PAGE_THEME(automatic, on, off) \
    "</section><section><h2>Thème de fête</h2><label>Bonnet, flocons et carillon<select id=\"theme\">" \
    "<option value=\"auto\"" automatic ">Automatique (1er décembre au 5 janvier)</option>" \
    "<option value=\"on\"" on ">Toujours</option><option value=\"off\"" off ">Jamais</option></select></label>" \
    "<p class=\"hint\" id=\"thememsg\" role=\"status\"></p>"

#define SLIDER(name, label, min, max, step) \
    "<label>" label " : <output></output><input type=\"range\" name=\"" name "\" min=\"" min "\" max=\"" max \
    "\" step=\"" step "\"></label>"

#define CHOICE(name, label, options) "<label>" label "<select name=\"" name "\">" options "</select></label>"

#define LEVELS "<option value=\"0\">Faible</option><option value=\"1\">Normale</option><option value=\"2\">Forte</option>"

// Les valeurs de la voix suivent l'ordre de la liste de prefs.c.
#define VOICE_OPTIONS \
    "<option value=\"0\">Kore</option><option value=\"1\">Puck</option><option value=\"2\">Charon</option>" \
    "<option value=\"3\">Fenrir</option><option value=\"4\">Aoede</option><option value=\"5\">Leda</option>" \
    "<option value=\"6\">Orus</option><option value=\"7\">Zephyr</option>"

#define PAGE_PARAMS \
    "<div class=\"tab\" id=\"params\"><form id=\"prefs\"><section><h2>Écoute</h2>" \
    SLIDER("wait_s", "Délai pour commencer à parler (s)", "3", "15", "1") \
    SLIDER("follow_s", "Délai pour répondre à Nova (s)", "3", "20", "1") \
    SLIDER("silence_ms", "Silence qui termine la phrase (ms)", "500", "3000", "100") \
    SLIDER("question_s", "Durée maximale d'une question (s)", "5", "30", "1") \
    CHOICE("wake_level", "Sensibilité de « Hey Nova »", LEVELS) \
    CHOICE("mic_level", "Sensibilité à la voix", LEVELS) \
    "</section><section><h2>Son</h2>" \
    SLIDER("volume", "Volume (%)", "0", "100", "5") \
    CHOICE("voice", "Voix de Nova", VOICE_OPTIONS) \
    SLIDER("ring_s", "Durée de la sonnerie (s)", "10", "300", "10") \
    "</section><section><h2>Écran</h2>" \
    SLIDER("sleep_s", "Mise en veille après (s)", "30", "1800", "30") \
    SLIDER("bright", "Luminosité (%)", "20", "100", "5") \
    SLIDER("dim", "Luminosité en veille (%)", "0", "50", "1") \
    "</section><section><h2>Assistant Hermes</h2>" \
    SLIDER("hermes_s", "Attente maximale (s)", "20", "95", "5") \
    "<button type=\"button\" id=\"preset\" class=\"ghost\">Valeurs par défaut</button>" \
    "<p class=\"hint\" id=\"pmsg\" role=\"status\"></p></section></form></div>"

#define PAGE_SCRIPT \
    "</section></div>" PAGE_PARAMS "<script>" \
    "const $=i=>document.getElementById(i),code=document.querySelector('input[name=code]');" \
    "async function send(url,data,out,done){try{const r=await fetch(url,{method:'POST'," \
    "signal:AbortSignal.timeout?AbortSignal.timeout(8000):undefined," \
    "body:new URLSearchParams({code:code?code.value:'',...data})});" \
    "$('off').hidden=true;" \
    /* Code refusé : il a changé, souvent après un redémarrage. Retour à sa saisie. */ \
    "if(r.status==403){location.replace('/');return}" \
    "if(r.ok){done(r);return}" \
    "out.textContent=r.status==409?'Nova est occupée, réessaie dans un instant.'" \
    ":r.status==503?'Voix indisponible : vérifie le Wi-Fi et la clé Gemini.'" \
    ":r.status==400?'Refusé : liste pleine (8 au plus) ou heure inconnue.'" \
    ":'Erreur de Nova, réessaie.'}" \
    "catch(_){$('off').hidden=false;out.textContent='Nova ne répond pas.'}}" \
    "$('emotions').onclick=e=>{const b=e.target.closest('button');if(!b)return;" \
    "send('/emotion',{name:b.dataset.e},$('msg'),()=>{$('msg').textContent=b.lastChild.textContent+' !';" \
    "b.classList.add('on');setTimeout(()=>b.classList.remove('on'),600)})};" \
    "$('voice').onclick=()=>{const v=$('voice'),on=v.dataset.on!='1';" \
    "send('/action',{name:on?'voice_on':'voice_off'},$('ctl'),()=>{v.dataset.on=on?'1':'0';" \
    "v.textContent='Hey Nova : '+(on?'activé':'désactivé');" \
    "$('ctl').textContent=on?'Nova écoute « Hey Nova ».':'Micro coupé au repos. Maintiens l\\'écran pour parler.'})};" \
    "$('theme').onchange=e=>send('/action',{name:'theme_'+e.target.value},$('thememsg')," \
    "()=>{$('thememsg').textContent='Enregistré.'});" \
    "$('sleep').onclick=()=>send('/action',{name:'sleep'},$('ctl'),()=>{$('ctl').textContent='Nova s\\'endort.'});" \
    "$('chat').onsubmit=e=>{e.preventDefault();const q=$('q'),text=q.value.trim();if(!text)return;" \
    "send('/chat',{text},$('said'),()=>{const li=document.createElement('li');li.textContent=text;" \
    "$('log').append(li);$('log').scrollTop=$('log').scrollHeight;q.value='';" \
    "$('said').textContent='Envoyé : écoute Nova.'})};" \
    "const two=n=>String(n).padStart(2,'0')," \
    "left=s=>(s>=3600?Math.floor(s/3600)+' h ':'')+two(Math.floor(s/60)%60)+':'+two(s%60);" \
    "function show(d){$('stop').hidden=!d.sonne;const ul=$('list');ul.textContent='';" \
    "for(const x of d.liste){const li=document.createElement('li'),t=document.createElement('span')," \
    "b=document.createElement('button');" \
    "t.textContent=(x.type=='minuteur'?'Minuteur : '+left(x.reste_s):'Alarme '+x.heure+(x.chaque_jour?', chaque jour':'')" \
    "+(x.bulletin?', avec bulletin':''))+(x.texte?' · '+x.texte:'');" \
    "b.textContent='Supprimer';b.className='ghost';b.onclick=()=>rem({op:'delete',id:x.id});li.append(t,b);ul.append(li)}" \
    "const c=$('town').city;if(document.activeElement!==c)c.value=d.ville;" \
    "$('rem').textContent=d.liste.length?'':'Rien de prévu.'}" \
    "const rem=data=>send('/reminders',data,$('rem'),async r=>show(await r.json()));" \
    "const note=()=>{const v=$('note').value.trim();$('note').value='';return v};" \
    "$('timer').onsubmit=e=>{e.preventDefault();rem({op:'timer',minutes:e.target.minutes.value,text:note()});e.target.reset()};" \
    "$('alarm').onsubmit=e=>{e.preventDefault();" \
    "rem({op:'alarm',time:e.target.time.value,text:note(),...($('daily').checked?{daily:'1'}:{})," \
    "...($('bulletin').checked?{bulletin:'1'}:{})})};" \
    "$('town').onsubmit=e=>{e.preventDefault();const c=e.target.city;c.blur();" \
    "send('/reminders',{op:'city',text:c.value.trim()},$('place'),()=>{$('place').textContent='Ville enregistrée.'})};" \
    "$('stop').onclick=()=>rem({op:'stop'});" \
    "function nets(data){send('/networks',data,$('netmsg'),async r=>{const d=await r.json(),ul=$('nets');ul.textContent='';" \
    "for(const n of d.liste){const li=document.createElement('li'),t=document.createElement('span')," \
    "b=document.createElement('button');t.textContent=n+(n==d.actuel?' · connecté':'');b.textContent='Supprimer';" \
    "b.className='ghost';b.onclick=()=>{if(confirm('Supprimer '+n+' ?'))nets({op:'delete',ssid:n})};li.append(t,b);ul.append(li)}" \
    "$('netmsg').textContent=d.refus?'Liste pleine : supprime d\\'abord un réseau.':d.liste.length+' sur 5'})}" \
    "$('addnet').onsubmit=e=>{e.preventDefault();const f=e.target;" \
    "nets({op:'add',ssid:f.ssid.value,pass:f.pass.value});f.reset()};" \
    "nets({op:'list'});" \
    "function hermes(data){send('/hermes',data,$('hmsg'),async r=>{const d=await r.json(),f=$('hermes');" \
    "f.url.value=d.url;if(!d.erreur){f.key.value=f.cid.value=f.secret.value=''}" \
    "$('hmsg').textContent=d.erreur||(d.pret?'Réglé : dis « demande à Hermes… ».':'Non réglé.')})}" \
    "$('hermes').onsubmit=e=>{e.preventDefault();const f=e.target;" \
    "hermes({op:'save',url:f.url.value.trim(),key:f.key.value.trim(),cid:f.cid.value.trim(),secret:f.secret.value.trim()})};" \
    "$('hclear').onclick=()=>{if(confirm('Retirer Hermes et ses clés ?'))hermes({op:'clear'})};" \
    "hermes({op:'status'});" \
    "const pf=$('prefs'),shown=e=>{if(e.type=='range')e.parentNode.querySelector('output').textContent=e.value};" \
    "function prefs(data){send('/prefs',data,$('pmsg'),async r=>{const d=await r.json();" \
    "for(const e of pf.elements)if(e.name in d){e.value=d[e.name];shown(e)}" \
    "$('pmsg').textContent=data.op=='get'?'':'Enregistré.'})}" \
    "pf.onsubmit=e=>e.preventDefault();pf.oninput=e=>shown(e.target);" \
    "pf.onchange=e=>prefs({op:'set',name:e.target.name,value:e.target.value});" \
    "$('preset').onclick=()=>{if(confirm('Revenir aux valeurs par défaut ?'))prefs({op:'reset'})};" \
    "prefs({op:'get'});" \
    "const nav=document.querySelector('nav');" \
    "function open(id){for(const b of nav.children){const on=b.dataset.t==id;b.setAttribute('aria-selected',on);" \
    "$(b.dataset.t).classList.toggle('on',on)}}" \
    "nav.onclick=e=>{const b=e.target.closest('button');if(b){open(b.dataset.t);history.replaceState(null,'','#'+b.dataset.t)}};" \
    /* Sans code, c'est le Wi-Fi de réglage : on arrive directement sur les réglages. */ \
    "const asked=location.hash.slice(1);open([...nav.children].some(b=>b.dataset.t==asked)?asked:code?'home':'setup');" \
    /* XMLHttpRequest plutôt que fetch : lui seul donne l'avancement de l'envoi. */ \
    "let sending=false;$('update').onsubmit=e=>{e.preventDefault();const f=e.target.bin.files[0];" \
    "if(!f||sending||!confirm('Installer '+f.name+' ?'))return;" \
    "const x=new XMLHttpRequest(),bar=$('bar'),out=$('upmsg'),end=t=>{sending=false;bar.hidden=true;out.textContent=t};" \
    "sending=true;bar.hidden=false;bar.value=0;out.textContent='Envoi en cours, ne débranche pas la carte.';" \
    "x.upload.onprogress=p=>{bar.value=100*p.loaded/p.total};" \
    "x.onload=()=>{if(x.status==403){location.replace('/');return}if(x.status!=200){end(x.responseText);return}" \
    "end('Installée. Redémarrage, la page se recharge dans 30 s.');setTimeout(()=>location.reload(),30000)};" \
    "x.onerror=()=>end('Envoi interrompu. Vérifie la version après rechargement.');" \
    "x.open('POST','/update');x.setRequestHeader('X-Nova-Code',encodeURIComponent(code?code.value:''));x.send(f)};" \
    /* Les notes viennent de GitHub : toujours en texte, jamais en HTML. */ \
    "let relTimer;function release(d){clearTimeout(relTimer);const busy=d.etat!='repos',n=$('notes'),g=$('getnew');" \
    "$('newmsg').textContent=d.etat=='recherche'?'Recherche en cours…'" \
    ":d.etat=='installation'?'Téléchargement : '+d.progres+' %. Ne débranche pas la carte.'" \
    ":d.etat=='redemarrage'?'Installée. Redémarrage, la page se recharge dans 30 s.'" \
    ":d.erreur?d.erreur:d.nouvelle?'Mise à jour disponible : '+d.nouvelle:d.verifie?'Nova est à jour.':'';" \
    "n.hidden=!d.nouvelle||!d.notes;n.textContent=d.notes;g.hidden=!d.nouvelle||busy;" \
    "g.textContent='Installer la version '+d.nouvelle;$('chk').disabled=busy;" \
    "nav.querySelector('[data-t=setup]').classList.toggle('new',!!d.nouvelle);" \
    "if(d.etat=='redemarrage'){setTimeout(()=>location.reload(),30000);return}" \
    "relTimer=setTimeout(()=>rel({op:'status'}),busy?1500:60000)}" \
    "const rel=data=>send('/release',data,$('newmsg'),async r=>release(await r.json()));" \
    "$('getnew').onclick=()=>{if(confirm($('getnew').textContent+' ?'))rel({op:'install'})};" \
    "$('chk').onclick=()=>rel({op:'check'});rel({op:'status'});" \
    "const poll=()=>{if(!document.hidden&&!sending)rem({op:'list'})};" \
    /* Au retour sur l'onglet, on vérifie tout de suite au lieu d'attendre le prochain tour. */ \
    "document.addEventListener('visibilitychange',poll);rem({op:'list'});setInterval(poll,2000);" \
    "</script>"
