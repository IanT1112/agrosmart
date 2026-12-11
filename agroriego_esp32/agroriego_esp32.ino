/*
  AgroRiego Smart - Firmware del prototipo (ESP32)
  Grupo 4 - UPAO 2026 - ISIA-113

  Hardware:
    - ESP32 DevKit V1
    - Sensor capacitivo de humedad de suelo v1.2 (salida analogica) -> GPIO 34
    - Sensor de temperatura de suelo DS18B20 (sumergible)          -> GPIO 4 (+ resistencia 4.7k a 3.3V)
    - Modulo rele 1 canal (bomba o electrovalvula)                  -> GPIO 26
    - LED de estado (opcional)                                      -> GPIO 2 (LED integrado)

  Librerias (Gestor de librerias del Arduino IDE):
    - OneWire
    - DallasTemperature
    (WiFi, WebServer y Preferences vienen con el core ESP32)

  Funciones:
    - Lee humedad y temperatura del suelo cada 5 s.
    - Decide REGAR / ESPERAR / DETENER segun cultivo, fase y lecturas.
    - Modo ASISTIDO: recomienda y el productor confirma desde el celular.
    - Modo AUTOMATICO: activa o detiene la bomba solo.
    - Alerta de exceso de agua y de falla de sensor.
    - Panel web en http://<ip-del-esp32>/ y API JSON en /api/estado.
    - Guarda cultivo, fase y modo en memoria (no se pierden al apagar).

  NOTA: los rangos de humedad son referenciales; deben validarse con un agronomo
  y calibrar el sensor (valores SECO y MOJADO) en el suelo de cada parcela.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <OneWire.h>
#include <DallasTemperature.h>

// ------------------------- CONFIGURACION -------------------------
const char* WIFI_SSID  = "TU_RED_WIFI";      // si no conecta, crea su propia red
const char* WIFI_PASS  = "TU_CLAVE_WIFI";
const char* AP_SSID    = "AgroRiego-Smart";  // red propia del equipo (modo AP)
const char* AP_PASS    = "agroriego2026";

const int PIN_HUMEDAD  = 34;
const int PIN_TEMP     = 4;
const int PIN_RELE     = 26;
const int PIN_LED      = 2;
const bool RELE_ACTIVO_EN_BAJO = true;       // la mayoria de modulos rele se activan con LOW

// Calibracion del sensor capacitivo (lectura ADC en aire seco y en agua)
const int ADC_SECO   = 3000;
const int ADC_MOJADO = 1200;

const float TEMP_CALOR        = 30.0;   // C
const int   AJUSTE_CALOR      = 5;      // puntos de humedad
const int   MARGEN_EXCESO     = 3;      // puntos sobre el maximo
const unsigned long MAX_MS_BOMBA   = 3UL * 60UL * 60UL * 1000UL;  // 3 h maximo seguido
const unsigned long INTERVALO_LECTURA = 5000;                     // 5 s

// ------------------------- PERFILES HIDRICOS -------------------------
struct Fase   { const char* nombre; int hMin; int hObj; int hMax; };
struct Cultivo{ const char* nombre; Fase fases[4]; };

const Cultivo CULTIVOS[] = {
  {"arroz",     {{"establecimiento",80,90,100},{"macollamiento",75,88,100},{"floracion",85,95,100},{"maduracion",55,65,80}}},
  {"maiz",      {{"establecimiento",55,65,80}, {"desarrollo",50,62,78},    {"floracion",60,70,82},  {"maduracion",40,50,70}}},
  {"cebolla",   {{"establecimiento",60,70,82}, {"desarrollo",55,65,80},    {"bulbificacion",60,70,80},{"maduracion",35,45,65}}},
  {"palta",     {{"brotacion",50,60,75},       {"floracion",55,65,75},     {"fructificacion",55,65,78},{"cosecha",45,55,70}}},
  {"esparrago", {{"establecimiento",55,65,80}, {"desarrollo",50,60,75},    {"agoste",30,40,55},     {"cosecha",50,60,75}}},
};
const int N_CULTIVOS = sizeof(CULTIVOS) / sizeof(CULTIVOS[0]);

// ------------------------- ESTADO -------------------------
WebServer server(80);
Preferences prefs;
OneWire oneWire(PIN_TEMP);
DallasTemperature sensorTemp(&oneWire);

int   cultivoIdx = 2;          // cebolla por defecto
int   faseIdx    = 1;
bool  modoAuto   = false;      // false = asistido
bool  bombaOn    = false;
bool  riegoConfirmado = false; // en modo asistido, el productor aprobo regar
unsigned long bombaInicio = 0;
unsigned long ultimaLectura = 0;

float humedad = -1;
float temperatura = NAN;
String decision = "ESPERAR";
String motivo   = "Iniciando";
String alerta   = "";

unsigned long riegosActivados = 0;
unsigned long msBombaTotal    = 0;

// ------------------------- FUNCIONES -------------------------
void setBomba(bool on) {
  if (on == bombaOn) return;
  bombaOn = on;
  digitalWrite(PIN_RELE, (on ^ RELE_ACTIVO_EN_BAJO) ? HIGH : LOW);
  digitalWrite(PIN_LED, on ? HIGH : LOW);
  if (on) {
    bombaInicio = millis();
    riegosActivados++;
  } else {
    msBombaTotal += millis() - bombaInicio;
    riegoConfirmado = false;
  }
}

float leerHumedad() {
  long suma = 0;
  for (int i = 0; i < 10; i++) { suma += analogRead(PIN_HUMEDAD); delay(5); }
  int raw = suma / 10;
  if (raw < 200 || raw > 4000) return -1;   // sensor desconectado o en corto
  float pct = 100.0 * (ADC_SECO - raw) / (float)(ADC_SECO - ADC_MOJADO);
  return constrain(pct, 0, 100);
}

float leerTemperatura() {
  sensorTemp.requestTemperatures();
  float t = sensorTemp.getTempCByIndex(0);
  return (t == DEVICE_DISCONNECTED_C) ? NAN : t;
}

// Motor de decision (mismo criterio que el simulador en Python)
void decidir() {
  const Fase& f = CULTIVOS[cultivoIdx].fases[faseIdx];
  int hMin = f.hMin;
  alerta = "";

  if (humedad < 0) {
    decision = "DETENER"; motivo = "Lectura de sensor invalida"; alerta = "FALLA_SENSOR";
    return;
  }
  if (!isnan(temperatura) && temperatura >= TEMP_CALOR) {
    hMin = min(hMin + AJUSTE_CALOR, f.hObj - 1);
  }
  if (humedad >= f.hMax + MARGEN_EXCESO) {
    decision = "DETENER"; motivo = "Exceso de agua"; alerta = "EXCESO_AGUA";
  } else if (humedad >= f.hObj) {
    decision = bombaOn ? "DETENER" : "ESPERAR";
    motivo = bombaOn ? "Humedad objetivo alcanzada" : "Humedad suficiente";
  } else if (humedad < hMin) {
    decision = "REGAR"; motivo = "Humedad baja para " + String(CULTIVOS[cultivoIdx].nombre);
  } else {
    decision = bombaOn ? "REGAR" : "ESPERAR";
    motivo = bombaOn ? "Completando riego hasta el objetivo" : "Humedad en rango";
  }

  if (bombaOn && millis() - bombaInicio > MAX_MS_BOMBA) {
    decision = "DETENER"; motivo = "Tiempo maximo de bomba alcanzado"; alerta = "BOMBA_TIEMPO";
  }
}

void aplicarDecision() {
  if (decision == "DETENER" || decision == "ESPERAR") {
    if (decision == "DETENER") setBomba(false);
    if (decision == "ESPERAR" && bombaOn && modoAuto) setBomba(false);
    if (decision == "ESPERAR") riegoConfirmado = false;
    return;
  }
  // decision == REGAR
  if (modoAuto || riegoConfirmado) setBomba(true);
}

void guardarConfig() {
  prefs.putInt("cultivo", cultivoIdx);
  prefs.putInt("fase", faseIdx);
  prefs.putBool("auto", modoAuto);
}

// ------------------------- WEB -------------------------
String jsonEstado() {
  const Fase& f = CULTIVOS[cultivoIdx].fases[faseIdx];
  String j = "{";
  j += "\"cultivo\":\"" + String(CULTIVOS[cultivoIdx].nombre) + "\",";
  j += "\"fase\":\"" + String(f.nombre) + "\",";
  j += "\"cultivoIdx\":" + String(cultivoIdx) + ",\"faseIdx\":" + String(faseIdx) + ",";
  j += "\"rango\":[" + String(f.hMin) + "," + String(f.hObj) + "," + String(f.hMax) + "],";
  j += "\"humedad\":" + String(humedad, 1) + ",";
  j += "\"temperatura\":" + (isnan(temperatura) ? String("null") : String(temperatura, 1)) + ",";
  j += "\"decision\":\"" + decision + "\",\"motivo\":\"" + motivo + "\",";
  j += "\"alerta\":\"" + alerta + "\",";
  j += "\"modo\":\"" + String(modoAuto ? "automatico" : "asistido") + "\",";
  j += "\"bomba\":" + String(bombaOn ? "true" : "false") + ",";
  unsigned long msTotal = msBombaTotal + (bombaOn ? millis() - bombaInicio : 0);
  j += "\"riegosActivados\":" + String(riegosActivados) + ",";
  j += "\"minutosBomba\":" + String(msTotal / 60000UL);
  j += "}";
  return j;
}

String jsonCultivos() {
  String j = "[";
  for (int c = 0; c < N_CULTIVOS; c++) {
    if (c) j += ",";
    j += "{\"nombre\":\"" + String(CULTIVOS[c].nombre) + "\",\"fases\":[";
    for (int i = 0; i < 4; i++) {
      if (i) j += ",";
      j += "\"" + String(CULTIVOS[c].fases[i].nombre) + "\"";
    }
    j += "]}";
  }
  return j + "]";
}

const char PAGINA[] PROGMEM = R"HTML(
<!DOCTYPE html><html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>AgroRiego Smart</title>
<style>
body{font-family:system-ui,Arial;background:#f5f1e6;color:#1d3b2a;margin:0;padding:16px;max-width:480px;margin:auto}
h1{font-size:22px;margin:4px 0 12px}
.card{background:#fff;border-radius:12px;padding:14px;margin-bottom:12px;box-shadow:0 1px 3px #0002}
.dec{font-size:34px;font-weight:700;text-align:center;padding:10px;border-radius:10px;color:#fff}
.REGAR{background:#2a7de1}.ESPERAR{background:#4d8b31}.DETENER{background:#c0392b}
.row{display:flex;gap:10px}.row>div{flex:1;text-align:center}
.big{font-size:28px;font-weight:700}
select,button{width:100%;padding:10px;margin-top:6px;font-size:16px;border-radius:8px;border:1px solid #bbb}
button{background:#1d3b2a;color:#fff;border:none}
.alerta{background:#fdecea;color:#c0392b;font-weight:700;padding:10px;border-radius:8px;display:none}
small{color:#666}
</style></head><body>
<h1>🌱 AgroRiego Smart</h1>
<div id="alerta" class="alerta"></div>
<div class="card"><div id="dec" class="dec">...</div>
<p id="motivo" style="text-align:center;margin:8px 0 0"></p>
<button id="btnConf" onclick="api('/api/confirmar')" style="display:none;background:#2a7de1">✅ Confirmar riego</button>
<button id="btnStop" onclick="api('/api/detener')" style="display:none;background:#c0392b">⛔ Detener bomba</button></div>
<div class="card row">
<div><small>Humedad suelo</small><div class="big" id="hum">--</div><small id="rango"></small></div>
<div><small>Temperatura</small><div class="big" id="tem">--</div><small id="bomba"></small></div></div>
<div class="card"><small>Cultivo</small><select id="cul" onchange="llenarFases()"></select>
<small>Fase</small><select id="fas"></select>
<small>Modo</small><select id="modo"><option value="asistido">Asistido (yo confirmo)</option><option value="automatico">Automático</option></select>
<button onclick="guardar()">Guardar configuración</button></div>
<div class="card"><small>Métricas: <span id="met"></span></small></div>
<script>
let cultivos=[],cargado=false;
async function api(u){await fetch(u,{method:'POST'});act();}
function llenarFases(sel){const c=cultivos[document.getElementById('cul').value];
 document.getElementById('fas').innerHTML=c.fases.map((f,i)=>`<option value="${i}">${f}</option>`).join('');
 if(sel!==undefined)document.getElementById('fas').value=sel;}
async function guardar(){const q=`cultivo=${cul.value}&fase=${fas.value}&modo=${modo.value}`;
 await fetch('/api/config?'+q,{method:'POST'});act();}
async function act(){
 const e=await (await fetch('/api/estado')).json();
 if(!cargado){cultivos=await (await fetch('/api/cultivos')).json();
  cul.innerHTML=cultivos.map((c,i)=>`<option value="${i}">${c.nombre}</option>`).join('');
  cul.value=e.cultivoIdx;llenarFases(e.faseIdx);modo.value=e.modo;cargado=true;}
 dec.textContent=e.decision;dec.className='dec '+e.decision;motivo.textContent=e.motivo;
 hum.textContent=e.humedad<0?'ERR':e.humedad+'%';tem.textContent=e.temperatura===null?'--':e.temperatura+'°C';
 rango.textContent=`ideal ${e.rango[0]}–${e.rango[2]}% (obj ${e.rango[1]}%)`;
 bomba.textContent='Bomba: '+(e.bomba?'ENCENDIDA':'apagada');
 btnConf.style.display=(e.modo==='asistido'&&e.decision==='REGAR'&&!e.bomba)?'block':'none';
 btnStop.style.display=e.bomba?'block':'none';
 const txt={EXCESO_AGUA:'⚠️ Exceso de agua en la parcela',FALLA_SENSOR:'⚠️ Falla del sensor de humedad',BOMBA_TIEMPO:'⚠️ Bomba detenida por tiempo máximo'};
 alerta.style.display=e.alerta?'block':'none';alerta.textContent=txt[e.alerta]||e.alerta;
 met.textContent=`${e.riegosActivados} riegos · ${e.minutosBomba} min de bomba`;}
act();setInterval(act,5000);
</script></body></html>
)HTML";

void rutasWeb() {
  server.on("/", []() { server.send_P(200, "text/html", PAGINA); });
  server.on("/api/estado", []() { server.send(200, "application/json", jsonEstado()); });
  server.on("/api/cultivos", []() { server.send(200, "application/json", jsonCultivos()); });

  server.on("/api/config", HTTP_POST, []() {
    if (server.hasArg("cultivo")) {
      int c = server.arg("cultivo").toInt();
      if (c >= 0 && c < N_CULTIVOS) cultivoIdx = c;
    }
    if (server.hasArg("fase")) {
      int f = server.arg("fase").toInt();
      if (f >= 0 && f < 4) faseIdx = f;
    }
    if (server.hasArg("modo")) modoAuto = server.arg("modo") == "automatico";
    guardarConfig();
    decidir(); aplicarDecision();
    server.send(200, "application/json", jsonEstado());
  });

  server.on("/api/confirmar", HTTP_POST, []() {   // modo asistido: el productor aprueba
    if (decision == "REGAR") { riegoConfirmado = true; aplicarDecision(); }
    server.send(200, "application/json", jsonEstado());
  });

  server.on("/api/detener", HTTP_POST, []() {     // parada manual siempre disponible
    setBomba(false);
    server.send(200, "application/json", jsonEstado());
  });
}

// ------------------------- SETUP / LOOP -------------------------
void setup() {
  Serial.begin(115200);
  pinMode(PIN_RELE, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_RELE, RELE_ACTIVO_EN_BAJO ? HIGH : LOW);  // bomba apagada al iniciar
  analogReadResolution(12);
  sensorTemp.begin();

  prefs.begin("agroriego", false);
  cultivoIdx = constrain(prefs.getInt("cultivo", 2), 0, N_CULTIVOS - 1);
  faseIdx    = constrain(prefs.getInt("fase", 1), 0, 3);
  modoAuto   = prefs.getBool("auto", false);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Conectando a WiFi");
  for (int i = 0; i < 20 && WiFi.status() != WL_CONNECTED; i++) { delay(500); Serial.print("."); }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\nPanel: http://%s/\n", WiFi.localIP().toString().c_str());
  } else {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    Serial.printf("\nSin WiFi. Conectate a la red '%s' y abre http://%s/\n",
                  AP_SSID, WiFi.softAPIP().toString().c_str());
  }

  rutasWeb();
  server.begin();
}

void loop() {
  server.handleClient();

  if (millis() - ultimaLectura >= INTERVALO_LECTURA) {
    ultimaLectura = millis();
    humedad = leerHumedad();
    temperatura = leerTemperatura();
    decidir();
    aplicarDecision();
    Serial.printf("[%s/%s] Humedad: %.1f%%  Temp: %.1fC  ->  %s (%s) %s\n",
                  CULTIVOS[cultivoIdx].nombre, CULTIVOS[cultivoIdx].fases[faseIdx].nombre,
                  humedad, temperatura, decision.c_str(), motivo.c_str(), alerta.c_str());
  }
}
