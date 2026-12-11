// ---------- Datos (copiados del firmware agroriego_esp32.ino) ----------
const PERFILES = {
  arroz:     {establecimiento:[80,90,100], macollamiento:[75,88,100], floracion:[85,95,100], maduracion:[55,65,80]},
  maiz:      {establecimiento:[55,65,80],  desarrollo:[50,62,78],     floracion:[60,70,82],  maduracion:[40,50,70]},
  cebolla:   {establecimiento:[60,70,82],  desarrollo:[55,65,80],     bulbificacion:[60,70,80], maduracion:[35,45,65]},
  palta:     {brotacion:[50,60,75],        floracion:[55,65,75],      fructificacion:[55,65,78], cosecha:[45,55,70]},
  esparrago: {establecimiento:[55,65,80],  desarrollo:[50,60,75],     agoste:[30,40,55],     cosecha:[50,60,75]},
};
const ALERTAS = {
  EXCESO_AGUA:'⚠️ Exceso de agua en la parcela',
  FALLA_SENSOR:'⚠️ Falla del sensor de humedad',
  BOMBA_TIEMPO:'⚠️ Bomba detenida por tiempo máximo',
};
const COLOR = {REGAR:'#2a7de1', ESPERAR:'#4d8b31', DETENER:'#c0392b'};

// ---------- Estados de pantalla ----------
const ESTADOS = [
  {t:'Asistido · recomienda regar', d:'REGAR', m:'Humedad baja para cebolla', h:48.3, temp:24.1, bomba:false, modo:'asistido', conf:true,
   desc:'La humedad (48 %) está bajo el mínimo de cebolla en desarrollo (55 %). Aparece <b>Confirmar riego</b>; el productor decide.'},
  {t:'Asistido · regando', d:'REGAR', m:'Completando riego hasta el objetivo', h:58.7, temp:25.0, bomba:true, modo:'asistido', riegos:4, min:96,
   desc:'Tras confirmar, la bomba sigue hasta el objetivo (65 %), aunque ya pasó el mínimo. Siempre hay un botón para <b>Detener</b>.'},
  {t:'En rango · esperar', d:'ESPERAR', m:'Humedad suficiente', h:66.2, temp:22.8, bomba:false, modo:'asistido', riegos:4, min:118,
   desc:'Objetivo alcanzado y bomba apagada. No hay acción; esto cuenta como <b>riego evitado</b> frente al horario fijo.'},
  {t:'Calor · automático', d:'REGAR', m:'Humedad baja para cebolla', h:58.4, temp:31.6, bomba:true, modo:'automatico', hot:true, riegos:5, min:131,
   desc:'Con el suelo a 31.6 °C (≥ 30), el mínimo sube de 55 a 60 %. Con 58 % el modo automático <b>adelanta el riego</b> por su cuenta.'},
  {t:'Alerta · exceso de agua', d:'DETENER', m:'Exceso de agua', h:85.4, temp:21.3, bomba:false, modo:'automatico', alerta:'EXCESO_AGUA', riegos:5, min:149,
   desc:'85 % es más que el máximo + 3 (83 %), por ejemplo después de una lluvia. Se bloquea el riego y aparece la <b>alerta roja</b>.'},
  {t:'Alerta · falla de sensor', d:'DETENER', m:'Lectura de sensor invalida', h:-1, temp:null, bomba:false, modo:'automatico', alerta:'FALLA_SENSOR', riegos:5, min:149,
   desc:'Sensor desconectado o en corto (lectura fuera de 200–4000). Por seguridad <b>no se riega</b> y se muestra ERR.'},
  {t:'Seguridad · 3 h de bomba', d:'DETENER', m:'Tiempo maximo de bomba alcanzado', h:52.0, temp:26.4, bomba:false, modo:'automatico', alerta:'BOMBA_TIEMPO', riegos:6, min:329,
   desc:'Si la bomba lleva más de 3 h seguidas, se apaga sola. Así se evita que una fuga o un sensor mal puesto inunde la parcela.'},
];

function pantalla(e){
  const [mn,ob,mx] = PERFILES.cebolla.desarrollo;
  const hum = e.h < 0 ? 'ERR' : e.h.toFixed(1)+'%';
  const tem = e.temp === null ? '--' : e.temp.toFixed(1)+'°C';
  const al  = e.alerta ? `<div class="alerta">${ALERTAS[e.alerta]}</div>` : '';
  const conf = (e.modo==='asistido' && e.d==='REGAR' && !e.bomba) ? `<button class="btn pulse" style="background:#2a7de1">✅ Confirmar riego</button>` : '';
  const stop = e.bomba ? `<button class="btn" style="background:#c0392b">⛔ Detener bomba</button>` : '';
  const modo = e.modo==='asistido' ? 'Asistido (yo confirmo)' : 'Automático';
  return `
  <div class="phone"><div class="screen">
    <div class="status"><span>9:41</span><span>📶 ▮▮▮</span></div>
    <div class="url">🔒 192.168.4.1</div>
    <div class="ui">
      <h1>🌱 AgroRiego Smart</h1>
      ${al}
      <div class="card">
        <div class="dec ${e.d}">${e.d}</div>
        <p class="motivo">${e.m}</p>
        ${conf}${stop}
      </div>
      <div class="card row">
        <div><small>Humedad suelo</small><div class="big">${hum}</div><small>ideal ${mn}–${mx}% (obj ${ob}%)</small></div>
        <div><small>Temperatura</small><div class="big ${e.hot?'hot':''}">${tem}</div><small>Bomba: ${e.bomba?'ENCENDIDA':'apagada'}</small></div>
      </div>
      <div class="card">
        <small>Cultivo</small><div class="sel">cebolla</div>
        <small>Fase</small><div class="sel">desarrollo</div>
        <small>Modo</small><div class="sel">${modo}</div>
        <button class="btn">Guardar configuración</button>
      </div>
      <div class="card"><small>Métricas: ${e.riegos??3} riegos · ${e.min??74} min de bomba</small></div>
    </div>
  </div></div>`;
}

const screens = document.getElementById('screens');
ESTADOS.forEach((e,i)=>{
  const f = document.createElement('div');
  f.className = 'frame';
  f.id = 'pantalla-'+(i+1);
  f.dataset.name = `${String(i+1).padStart(2,'0')} ${e.t}`;
  f.innerHTML = `<div class="flabel"><span class="dot" style="background:${COLOR[e.d]}"></span>${String(i+1).padStart(2,'0')} · ${e.t}</div>
    ${pantalla(e)}<div class="fdesc">${e.desc}</div>`;
  screens.appendChild(f);
});

// ---------- Perfiles ----------
const prof = document.getElementById('profiles');
Object.entries(PERFILES).forEach(([c,fases])=>{
  let rows = '';
  Object.entries(fases).forEach(([f,[mn,ob,mx]])=>{
    rows += `<div class="prow" title="${mn} · ${ob} · ${mx} %"><span>${f}</span>
      <div class="ptrack"><div class="pband" style="left:${mn}%;width:${mx-mn}%"></div><div class="pobj" style="left:calc(${ob}% - 1px)"></div></div></div>`;
  });
  prof.insertAdjacentHTML('beforeend', `<div class="pcard"><h5>${c==='maiz'?'maíz':c==='esparrago'?'espárrago':c}</h5>${rows}</div>`);
});

// ---------- Capas ----------
const ll = document.getElementById('layerlist');
document.querySelectorAll('.board').forEach(b=>{
  ll.insertAdjacentHTML('beforeend', `<div class="lyr" data-go="${b.id}">${b.dataset.name}</div>`);
  if (b.id==='pantallas') document.querySelectorAll('.frame').forEach(f=>
    ll.insertAdjacentHTML('beforeend', `<div class="lyr child" data-go="${f.id}">${f.dataset.name}</div>`));
});

// ---------- Pan & zoom ----------
const vp = document.getElementById('viewport'), cv = document.getElementById('canvas'), zl = document.getElementById('zlabel');
let s = 1, x = 0, y = 0;
function apply(){ cv.style.transform = `translate(${x}px,${y}px) scale(${s})`; zl.textContent = Math.round(s*100)+'%'; }
function zoomAt(ns, cx, cy){
  ns = Math.min(3, Math.max(0.1, ns));
  x = cx - (cx - x) * ns / s; y = cy - (cy - y) * ns / s; s = ns; apply();
}
function fit(){
  const r = vp.getBoundingClientRect();
  s = Math.min(1, (r.width - 40) / cv.scrollWidth); x = 20; y = 20; apply();
}
function goTo(id){
  const el = document.getElementById(id); if(!el) return;
  const r = vp.getBoundingClientRect();
  let ox = 0, oy = 0, n = el;
  while(n && n !== cv){ ox += n.offsetLeft; oy += n.offsetTop; n = n.offsetParent; }
  const ns = Math.min(1, (r.width - 80) / el.offsetWidth, el.classList.contains('frame') ? (r.height-60)/el.offsetHeight : 1);
  s = Math.max(ns, 0.25);
  x = 40 - ox * s; y = 40 - oy * s;
  cv.style.transition = 'transform .35s ease'; apply();
  setTimeout(()=>cv.style.transition='', 380);
  document.querySelectorAll('.tab').forEach(t=>t.classList.toggle('active', t.dataset.go===id));
}
vp.addEventListener('wheel', ev=>{
  ev.preventDefault();
  const r = vp.getBoundingClientRect();
  if (ev.ctrlKey || ev.metaKey) zoomAt(s * Math.exp(-ev.deltaY * 0.01), ev.clientX - r.left, ev.clientY - r.top);
  else { x -= ev.deltaX; y -= ev.deltaY; apply(); }
}, {passive:false});
let drag = null;
vp.addEventListener('pointerdown', ev=>{ drag = {px:ev.clientX, py:ev.clientY, x, y}; vp.classList.add('drag'); vp.setPointerCapture(ev.pointerId); });
vp.addEventListener('pointermove', ev=>{ if(!drag) return; x = drag.x + ev.clientX - drag.px; y = drag.y + ev.clientY - drag.py; apply(); });
vp.addEventListener('pointerup', ()=>{ drag = null; vp.classList.remove('drag'); });
const center = ()=>{ const r = vp.getBoundingClientRect(); return [r.width/2, r.height/2]; };
document.getElementById('zin').onclick  = ()=>zoomAt(s*1.2, ...center());
document.getElementById('zout').onclick = ()=>zoomAt(s/1.2, ...center());
document.getElementById('zfit').onclick = fit;
document.querySelectorAll('[data-go]').forEach(b=>b.addEventListener('click', ()=>goTo(b.dataset.go)));
window.addEventListener('load', fit);
