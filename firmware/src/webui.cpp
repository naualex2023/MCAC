#include "webui.h"
#include "config.h"
#include "storage.h"
#include "sensor.h"
#include "pid.h"
#include "machine.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <ArduinoOTA.h>

WebUi webui;

static AsyncWebServer server(80);

// Температура насыщенного пара воды по ИЗБЫТОЧНОМУ давлению, бар (Антуан, ~99–374 °C)
static float tsatC(float barGauge) {
  const double Pmm = (barGauge + 1.013) * 750.062; // abs бар → мм рт. ст.
  const double A = 8.14019, B = 1810.94, C = 244.485;
  return (float)(B / (A - log10(Pmm)) - C);
}

// Последний ответ платы по калибровке — виден в UI (нельзя доверять невидимому)
static char g_calMsg[96] = "ожидание";

// ---------- Встроенная страница (PROGMEM) ----------
static const char INDEX_HTML[] PROGMEM = R"html(<!DOCTYPE html>
<html lang="ru"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>MCAC автоклав</title><style>
body{font-family:system-ui;margin:14px;background:#12141a;color:#eee}
.card{background:#1e2128;border-radius:10px;padding:14px;margin-bottom:12px}
.big{font-size:2.4rem;font-weight:600}
label{display:inline-block;width:100px}input{width:100px;background:#2a2d33;color:#eee;
border:1px solid #444;border-radius:5px;padding:4px}
button{background:#3a7bd5;color:#fff;border:0;border-radius:6px;padding:9px 18px;
margin:4px;font-size:1rem}button.stop{background:#c0392b}
a{color:#7fb3ff}.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center}
.st-idle{color:#6db3ff;font-weight:600}.st-heat{color:#ff6b5e;font-weight:600}
.st-hold{color:#4ecb71;font-weight:600}.st-done{color:#9ae6b4;font-weight:600}
.st-cal{color:#e6a23c;font-weight:600}.st-alarm{color:#ff2d2d;font-weight:800}
</style></head><body><h2>Автоклав MCAC</h2>
<div class="card"><div class="row"><span>Состояние: <b id="st">—</b></span>
<span>Датчик: <b id="sn">—</b></span></div>
<div class="big"><span id="t">--.-</span> °C</div>
<div>Уставка: <b id="sp">—</b> °C · Мощность: <b id="out">—</b>%</div>
<div>Выдержка: <b id="rem">—</b> · Цикл: <b id="cyc">—</b> <span id="pa" style="color:#f0ad4e"></span></div>
<div id="al" style="color:#ff6b6b;font-weight:600"></div></div>
<div class="card"><button onclick="cmd('start')">Старт</button>
<button class="stop" onclick="cmd('stop')">Стоп</button></div>
<div class="card"><h3>Параметры</h3>
<div class="row"><label>Уставка °C</label><input id="i_sp" type="number" step="0.5">
<label>Выдержка мин</label><input id="i_hm" type="number" step="1"></div>
<div class="row"><label>Калибр. ±°C</label><input id="i_cal" type="number" step="0.1">
<label>Kp / Ki / Kd</label><input id="i_kp" type="number" step="0.5">
<input id="i_ki" type="number" step="0.05"><input id="i_kd" type="number" step="5"></div>
<button onclick="save()">Сохранить</button></div>
<div class="card"><h3>Калибровка по манометру (2 точки)</h3>
<div>R датчика: <b id="res">—</b> Ом · ADC <b id="adc">—</b> (<b id="vn">—</b> В) · режим: <b id="calm">offset</b></div>
<div class="row" style="font-size:.85rem;color:#9ab">Т₁ — момент закрытия выпускного клапана (P≈0, воздух стравлен!). Т₂ — рабочая точка. В КАЛ-режиме подход к цели плавный.</div>
<div class="row"><label>P₁ бар</label><input id="c_p1" type="number" step="0.05" value="0">
<span>T₁≈<b id="ct1">—</b>°C</span>
<button onclick="startCal(1)">Калибровать к P₁</button></div>
<div class="row"><label>P₂ бар</label><input id="c_p2" type="number" step="0.05" value="1.05">
<span>T₂≈<b id="ct2">—</b>°C</span>
<button onclick="startCal(2)">Калибровать к P₂</button></div>
<div class="row"><button onclick="post('/api/cmd',{action:'calhold'})">Стабилизировать (малая мощность)</button></div>
<div class="row"><button onclick="snap(1)">Снять R₁</button><button onclick="snap(2)">Снять R₂</button></div>
<div class="row"><label>R₁ Ом</label><input id="c_r1" type="number" step="10" style="width:90px">
<label>R₂ Ом</label><input id="c_r2" type="number" step="10" style="width:90px">
<button onclick="saveR()">Сохранить R</button></div>
<div class="row" style="font-size:.8rem;color:#9ab">Снятые R хранятся в памяти платы — перезагрузка не страшна.</div>
<div class="row"><b id="calmem">в памяти: R₁=— · R₂=— Ом</b></div>
<button onclick="calApply()">Подстроить B+R25</button>
<button class="stop" onclick="post('/api/calib',{action:'off'})">Сброс в offset-режим</button>
<div class="row"><span id="calmsg" style="font-size:.85rem;color:#ffd166">ответ платы: —</span></div></div>
<div class="card"><h3>Wi-Fi</h3><div class="row">
<input id="w_ssid" placeholder="SSID" style="width:150px">
<input id="w_pass" placeholder="пароль" style="width:150px">
<button onclick="setwifi()">Подключить</button></div>
<div>IP: <b id="ip">—</b> · <a href="/api/log" target="_blank">Журнал CSV</a></div></div>
<script>
const $=i=>document.getElementById(i);
function fmt(s){if(s==null)return '—';s=Math.max(0,s);const m=Math.floor(s/60),x=s%60;
return String(m).padStart(2,'0')+':'+String(x).padStart(2,'0');}
async function load(){try{const r=await fetch('/api/status');const d=await r.json();
$('st').textContent=d.state;$('sn').textContent=d.sensorOk?'OK':d.sensorErr;
$('t').textContent=d.temp==null?'--.-':(+d.temp).toFixed(1);
$('sp').textContent=d.setpoint;$('out').textContent=d.out.toFixed(0);
$('rem').textContent=fmt(d.remain);$('cyc').textContent=fmt(d.cycle);
$('pa').textContent=d.paused?'(пауза: T ниже уставки)':'';
$('al').textContent=d.alarm||'';$('ip').textContent=d.ip;
const cm={IDLE:'st-idle',HEATING:'st-heat',HOLD:'st-hold',DONE:'st-done',ALARM:'st-alarm',CAL:'st-cal'};
$('st').className=cm[d.state]||'';$('t').className=$('st').className;
$('res').textContent=d.res==null?'—':(+d.res).toFixed(0);
$('adc').textContent=(d.adc==null)?'—':d.adc;
$('vn').textContent=(d.adc==null)?'—':((+d.adc)*3.3/4095).toFixed(3);
$('calmsg').textContent='ответ платы: '+(d.calMsg||'—');
$('calm').textContent=d.calEn?('B='+Math.round(d.calB)+' · R25='+(d.calR25/1000).toFixed(2)+'k'):'offset '+(+d.calOffset).toFixed(1);
// поля R₁/R₂: автозаполнение только когда значение на сервере ИЗМЕНИЛОСЬ
// (иначе затрёт то, что пользователь только что ввёл) + видимая строка «в памяти»
const rs=(v)=>(v==null||isNaN(v))?null:(+v).toFixed(0);
const s1=rs(d.snapR1),s2=rs(d.snapR2);
if(load.p===undefined)load.p=[undefined,undefined];
[['c_r1',s1,0],['c_r2',s2,1]].forEach(([id,s,i])=>{
  const e=$(id);
  if(s!==load.p[i]&&document.activeElement!==e)e.value=s==null?'':s;});
load.p=[s1,s2];
$('calmem').textContent='в памяти: R₁='+(s1||'—')+' · R₂='+(s2||'—')+' Ом';
if(!load.f){load.f=1;$('i_sp').value=d.setpoint;$('i_hm').value=d.holdMin;
$('i_cal').value=d.calOffset;$('i_kp').value=d.kp;$('i_ki').value=d.ki;$('i_kd').value=d.kd;}
}catch(e){$('st').textContent='нет связи';}}
async function post(u,b){await fetch(u,{method:'POST',
headers:{'Content-Type':'application/json'},body:JSON.stringify(b)});load();}
function cmd(a){post('/api/cmd',{action:a});}
// --- калибровка по манометру: Tsat(P) та же формула Антуана, что и в прошивке ---
function tsat(p){const P=(p+1.013)*750.062,A=8.14019,B=1810.94,C=244.485;return B/(A-Math.log10(P))-C;}
function cph(){ $('ct1').textContent=tsat(+$('c_p1').value||0).toFixed(1);
                $('ct2').textContent=tsat(+$('c_p2').value||0).toFixed(1);}
$('c_p1').oninput=cph;$('c_p2').oninput=cph;cph();
function startCal(n){post('/api/cmd',{action:'cal',p:+$('c_p'+n).value});}
const rf=(v)=>(v==null||isNaN(v))?'—':Math.round(+v);   // формат R для сообщений
async function stat(){return await (await fetch('/api/status')).json();}
// POST /api/calib обрабатывается асинхронно — ждём, пока значение появится в памяти платы
async function waitR(n,want){let d=await stat();
for(let i=0;i<20;i++){const v=d['snapR'+n];
if(v!=null&&!isNaN(v)&&Math.abs(+v-want)<=2)break;
await new Promise(r=>setTimeout(r,200));d=await stat();}return d;}
async function snap(n){const s=await stat();
if(!s.sensorOk){alert('Датчик не в порядке — точку не снять');return;}
const want=+s.res; await post('/api/calib',{action:'snap'+n});
const d=await waitR(n,want); const v=d['snapR'+n];
if(v!=null&&!isNaN(v))$('c_r'+n).value=Math.round(+v);
alert(v==null||isNaN(v)?'НЕ сохранено: платой получено прочитанное R некорректно (обрыв/КЗ?)'
:'Сохранено в памяти платы: R'+n+'='+rf(v)+' Ом (T≈'+(+d.temp||0).toFixed(1)+' °C)');}
async function saveR(){const r1=+$('c_r1').value||null,r2=+$('c_r2').value||null;
if(r1==null&&r2==null){alert('Введите хотя бы одно значение R (Ом)');return;}
await post('/api/calib',{action:'setr',r1:r1,r2:r2});
const d=(r2!=null)?await waitR(2,r2):await waitR(1,r1);
if(d.snapR1!=null&&!isNaN(d.snapR1))$('c_r1').value=Math.round(+d.snapR1);
if(d.snapR2!=null&&!isNaN(d.snapR2))$('c_r2').value=Math.round(+d.snapR2);
alert('В памяти платы: R₁='+rf(d.snapR1)+' · R₂='+rf(d.snapR2)+' Ом');}
async function calApply(){const r1=+$('c_r1').value||null,r2=+$('c_r2').value||null;
await post('/api/calib',{action:'apply',p1:+$('c_p1').value,p2:+$('c_p2').value,r1:r1,r2:r2});
let d=await stat();
for(let i=0;i<15&&!/ПРИМЕНЕНО|ОТКЛОНЕНО|ошибка/.test(d.calMsg||'');i++){
await new Promise(r=>setTimeout(r,200));d=await stat();}
alert('Плата ответила: '+(d.calMsg||'нет ответа')+'\nB='+(d.calEn?Math.round(d.calB):'—')+
' R25='+(d.calEn?(d.calR25/1000).toFixed(2)+'k':'—'));}
function save(){post('/api/cmd',{action:'set',setpoint:+$('i_sp').value,holdMin:+$('i_hm').value,
calOffset:+$('i_cal').value,kp:+$('i_kp').value,ki:+$('i_ki').value,kd:+$('i_kd').value});}
async function setwifi(){await post('/api/wifi',{ssid:$('w_ssid').value,pass:$('w_pass').value});
alert('Сохранено. Плата перезагрузится и подключится к сети.');}
setInterval(load,2000);load();
</script></body></html>)html";

// ---------- JSON статуса ----------
static String statusJson() {
  JsonDocument doc;
  doc["state"]     = cstateStr(machine.state());
  doc["sensorOk"]  = sensor.ok();
  doc["sensorErr"] = sensor.statusStr();
  doc["adc"]       = sensor.adcRaw(); // сырой счёт ADC для отладки цепи датчика
  doc["res"]       = sensor.resist(); // Ом, сырое сопротивление (калибровка)
  if (!isnan(sensor.temp())) doc["temp"] = sensor.temp(); // иначе поле null
  doc["setpoint"]  = storage.s.setpoint;
  doc["holdMin"]   = storage.s.holdMin;
  doc["remain"]    = (machine.state() == CState::HOLD) ? machine.remainSec() : -1;
  doc["cycle"]     = machine.cycleSec();
  doc["out"]       = machine.lastPower();
  doc["paused"]    = machine.holdPaused();
  doc["alarm"]     = machine.alarmMsg();
  doc["calOffset"] = storage.s.calOffset;
  doc["calEn"]  = storage.s.calEn;   doc["calB"]   = storage.s.calB;
  doc["calR25"] = storage.s.calR25;  doc["snapR1"] = storage.s.calR1;
  doc["snapR2"] = storage.s.calR2;   doc["tref"] = machine.calTref();
  doc["adc"]    = sensor.adcRaw();   doc["calMsg"] = g_calMsg;
  doc["kp"] = storage.s.kp; doc["ki"] = storage.s.ki; doc["kd"] = storage.s.kd;
  doc["ip"]   = webui.apMode() ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
  doc["ssid"] = WiFi.SSID();
  doc["heap"] = ESP.getFreeHeap();
  String out; serializeJson(doc, out);
  return out;
}

// ---------- Журнал CSV ----------
static String logCsv() {
  String csv;
  csv.reserve(40 + machine.logLen * 30);
  csv += "t_s;temp_C;out_pct;state\n";
  for (size_t i = 0; i < machine.logLen; i++) {
    csv += machine.log[i].t; csv += ';';
    csv += String(machine.log[i].temp, 1); csv += ';';
    csv += String(machine.log[i].out);     csv += ';';   // uint8_t → число!
    csv += String(machine.log[i].state);   csv += '\n';  // uint8_t → число!
  }
  return csv;
}

// ---------- Обработчики команд ----------
static void handleCmd(uint8_t *data, size_t len) {
  JsonDocument doc;
  if (deserializeJson(doc, data, len)) return;

  const char *action = doc["action"] | "";
  if (strcmp(action, "start") == 0) machine.start();
  else if (strcmp(action, "stop") == 0) machine.stop();
  else if (strcmp(action, "cal") == 0) {
    const float p = doc["p"] | -99.0f;          // цель калибровки по манометру, бар изб.
    const float tref = tsatC(p);
    if (p >= 0.0f && tref >= CAL_TMIN && tref <= CAL_TMAX) machine.startCal(tref);
  }
  else if (strcmp(action, "calhold") == 0) machine.calHold(); // малая мощность для стабилизации

  if (!doc["setpoint"].isNull()) {
    float v = doc["setpoint"];
    if (v >= SETPOINT_MIN && v <= SETPOINT_MAX) storage.s.setpoint = v;
  }
  if (!doc["holdMin"].isNull()) {
    int v = doc["holdMin"];
    if (v >= 1 && v <= 999) storage.s.holdMin = v;
  }
  if (!doc["calOffset"].isNull()) {
    float v = doc["calOffset"];
    if (v >= -10.0f && v <= 10.0f) storage.s.calOffset = v;
  }
  if (!doc["kp"].isNull()) storage.s.kp = doc["kp"].as<float>();
  if (!doc["ki"].isNull()) storage.s.ki = doc["ki"].as<float>();
  if (!doc["kd"].isNull()) storage.s.kd = doc["kd"].as<float>();
  pid.setGains(storage.s.kp, storage.s.ki, storage.s.kd);
  storage.save();
}

// ---------- Калибровка по манометру (двухточечная: B + R25) ----------
// Диапазон намеренно широкий: у датчика 10 кОм/B3435 точка 121 °C — это всего ~600 Ом,
// а холодная точка (20 °C) — ~50 кОм; любой правдоподобный NTC должен пройти.
static bool rValid(float r) { return !isnan(r) && r > 100.0f && r < 3000000.0f; }

static void handleCalib(uint8_t *data, size_t len) {
  JsonDocument doc;
  if (deserializeJson(doc, data, len)) {
    snprintf(g_calMsg, sizeof(g_calMsg), "ошибка: испорченный запрос");
    return;
  }
  const char *action = doc["action"] | "";

  // «Снять R₁/R₂»: захват текущего сопротивления датчика, сохранение в NVS
  if (strcmp(action, "snap1") == 0 || strcmp(action, "snap2") == 0) {
    const int n = (action[4] == '1') ? 1 : 2;
    if (!sensor.ok()) {
      snprintf(g_calMsg, sizeof(g_calMsg), "ОТКАЗ: датчик не в порядке — R%d не снято", n);
      return;
    }
    const float v = sensor.resist();
    if (!rValid(v)) {
      snprintf(g_calMsg, sizeof(g_calMsg), "ОТКАЗ: R=%.0f Ом вне 100…3000000", (double)v);
      return;
    }
    if (n == 1) storage.s.calR1 = v; else storage.s.calR2 = v;
    storage.save();
    snprintf(g_calMsg, sizeof(g_calMsg), "записано в память: R%d=%.0f Ом", n, (double)v);
  }
  // Ручной ввод снятых значений (например, после перезагрузки платы)
  else if (strcmp(action, "setr") == 0) {
    const float r1 = doc["r1"] | NAN, r2 = doc["r2"] | NAN;
    int done = 0;
    if (rValid(r1)) { storage.s.calR1 = r1; done |= 1; }
    if (rValid(r2)) { storage.s.calR2 = r2; done |= 2; }
    if (done) {
      storage.save();
      snprintf(g_calMsg, sizeof(g_calMsg), "записано в память: %s%s R₁=%.0f R₂=%.0f",
               (done & 1) ? "R₁ " : "", (done & 2) ? "R₂ " : "",
               (double)storage.s.calR1, (double)storage.s.calR2);
    } else {
      snprintf(g_calMsg, sizeof(g_calMsg),
               "ОТКАЗ: нет годного R (нужно 100…3000000 Ом, только цифры)");
    }
  }
  else if (strcmp(action, "off") == 0) {
    storage.s.calEn = false; storage.save();
    snprintf(g_calMsg, sizeof(g_calMsg), "двухточечная отключена — работает offset");
  }
  else if (strcmp(action, "apply") == 0) {
    // значения можно прислать явно (из полей UI), иначе берём сохранённые в NVS
    const float r1 = doc["r1"] | NAN, r2 = doc["r2"] | NAN;
    if (rValid(r1)) storage.s.calR1 = r1;
    if (rValid(r2)) storage.s.calR2 = r2;

    const float p1 = doc["p1"] | -99.0f, p2 = doc["p2"] | -99.0f;
    const float T1 = tsatC(p1), T2 = tsatC(p2);
    if (!rValid(storage.s.calR1) || !rValid(storage.s.calR2)) {
      snprintf(g_calMsg, sizeof(g_calMsg), "ОТКЛОНЕНО: не хватает R₁ или R₂ (снимите/введите)");
    } else if (p1 < 0.0f || p2 > 3.0f || p2 <= p1) {
      snprintf(g_calMsg, sizeof(g_calMsg), "ОТКЛОНЕНО: давление P₁<P₂ вне 0…3 бар");
    } else if ((T2 - T1) < 5.0f) {
      snprintf(g_calMsg, sizeof(g_calMsg),
               "ОТКЛОНЕНО: точки ближе 5 °C (%.1f и %.1f) — раздвиньте P₁/P₂",
               (double)T1, (double)T2);
    } else {
      const float K1 = T1 + 273.15f, K2 = T2 + 273.15f;
      const float b   = logf(storage.s.calR1 / storage.s.calR2) / (1.0f / K1 - 1.0f / K2);
      const float r25 = storage.s.calR1 * expf(-b * (1.0f / K1 - 1.0f / 298.15f));
      if (b > 1500 && b < 9000 && r25 > 10 && r25 < 3000000) {
        storage.s.calB = b; storage.s.calR25 = r25; storage.s.calEn = true;
        storage.save();
        snprintf(g_calMsg, sizeof(g_calMsg), "ПРИМЕНЕНО: B=%.0f R25=%.2fk Ом",
                 (double)b, (double)(r25 / 1000.0));
      } else {
        snprintf(g_calMsg, sizeof(g_calMsg),
                 "ОТКЛОНЕНО: B=%.0f вне 1500…9000 — перепутаны точки?", (double)b);
      }
    }
    storage.save();   // фиксируем и вручную введённые R, даже если расчёт отклонён
  }
}

// ---------- Wi-Fi ----------
void WebUi::begin() {
  // STA из сохранённых настроек; 10 с на подключение
  if (strlen(storage.s.wifiSsid) > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(HOSTNAME);
    WiFi.begin(storage.s.wifiSsid, storage.s.wifiPass);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 10000) delay(100);
  }
  if (WiFi.status() != WL_CONNECTED) { // фолбэк: открытая точка-конфигуратор
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID);
    _apMode = true;
    Serial.printf("[WEB] AP mode: ssid=%s ip=%s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
  } else {
    Serial.printf("[WEB] STA connected: %s ip=%s\n",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  }

  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *r) {
    r->send(200, "text/html", INDEX_HTML);
  });
  server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest *r) {
    r->send(200, "application/json", statusJson());
  });
  server.on("/api/cmd", HTTP_POST,
    [](AsyncWebServerRequest *r) { r->send(200, "application/json", "{\"ok\":true}"); },
    NULL,
    [](AsyncWebServerRequest *r, uint8_t *data, size_t len, size_t i, size_t t) {
      handleCmd(data, len);
    });
  server.on("/api/calib", HTTP_POST,
    [](AsyncWebServerRequest *r) { r->send(200, "application/json", "{\"ok\":true}"); },
    NULL,
    [](AsyncWebServerRequest *r, uint8_t *data, size_t len, size_t i, size_t t) {
      handleCalib(data, len);
    });
  server.on("/api/wifi", HTTP_POST,
    [this](AsyncWebServerRequest *r) { r->send(200, "application/json", "{\"ok\":true}"); _restartAtMs = millis() + 800; },
    NULL,
    [this](AsyncWebServerRequest *r, uint8_t *data, size_t len, size_t i, size_t t) {
      JsonDocument doc;
      if (deserializeJson(doc, data, len)) return;
      strlcpy(storage.s.wifiSsid, doc["ssid"] | "", sizeof(storage.s.wifiSsid));
      strlcpy(storage.s.wifiPass, doc["pass"] | "", sizeof(storage.s.wifiPass));
      storage.save();
    });
  server.on("/api/log", HTTP_GET, [](AsyncWebServerRequest *r) {
    r->send(200, "text/csv", logCsv());
  });
  server.onNotFound([](AsyncWebServerRequest *r) { r->send(404, "text/plain", "404"); });
  server.begin();

  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.begin();
}

void WebUi::service() {
  if (_restartAtMs && millis() > _restartAtMs) ESP.restart();
  ArduinoOTA.handle(); // mDNS на ESP32 работает по внутренним таймерам — update() не нужен
}

