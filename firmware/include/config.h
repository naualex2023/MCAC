#pragma once
// ============================================================
//  MCAC v0.1 — конфигурация железа и параметров
//  ESP32 DevKit (WROOM-32) + LCD2004A/LCD1602(I2C) + SSR-25DA(2N7000) + NTC
// ============================================================

// ---------- Пины ----------
constexpr int PIN_SSR      = 25;   // на затвор 2N7000 через 150R (см. docs/ASSEMBLY.md)
constexpr int PIN_NTC_ADC  = 34;   // ADC1_CH6, input-only: середина делителя NTC
constexpr int PIN_BUZZER   = 26;   // опц.: активный зуммер через NPN; -1 если нет
constexpr int PIN_I2C_SDA  = 21;
constexpr int PIN_I2C_SCL  = 22;
constexpr uint8_t LCD_ADDR = 0x27; // если экран не отвечает — попробовать 0x3F
constexpr uint8_t LCD_COLS = 20;   // LCD 2004A (20×4); для 1602 — поставить 16/2
constexpr uint8_t LCD_ROWS = 4;    // рендер в ui_lcd.cpp адаптируется автоматически

// ---------- Датчик: штатный NTC (топология: 3V3 — R_DIV — [узел A] — NTC — GND) ----------
// ВАЖНО: после двухточечной калибровки по манометру значения ниже НЕ используются —
// берутся calB/calR25 из NVS. Ниже только стартовые (до первой калибровки) параметры.
// Замеренные опорные точки (манометр как эталон, делитель 10 кОм оставлен как есть):
//   P≈0     → T₁=99.8 °C  → R₁= 905 Ом  (узел A ≈ 0.274 В)
//   1.05 бар→ T₂=121.3 °C → R₂= 338 Ом  (узел A ≈ 0.108 В)
// Локальный B на этом горячем участке = 6745, R25 = 84.7 кОм — это ЭФФЕКТИВНЫЕ параметры
// модели под рабочий диапазон 95…125 °C (не паспортный B(25/85)); на холоде показание
// будет врать (10 кОм модель посчитает как ~56 °C) — на управление в рабочей зоне не влияет.
constexpr float NTC_R25  = 10000.0f; // Ом @25°C — стартовое до калибровки
constexpr float NTC_BETA = 3435.0f;   // B(25/85°C) — стартовое до калибровки (замер 5→100 °C)
constexpr float DIV_R    = 10000.0f;  // Ом, резистор делителя 1% (10к — совпадает с R25 датчика 10к)
// Топология делителя (перестройка — 2 провода, см. ASSEMBLY §3.1a):
//   0 — NTC у 3V3 (историч.):  3V3—NTC—узел—R_DIV—GND  (обрыв/КЗ НЕ различимы)
//   1 — NTC у GND (рекоменд.): 3V3—R_DIV—узел—NTC—GND  (обрыв→adc≈VREF, КЗ→adc≈0)
constexpr int   NTC_TOPOLOGY = 1;   // сменить на 1 после перестройки проводки
constexpr float VREF     = 3.3f;
constexpr int   ADC_MAX  = 4095;

// ---------- Цикл стерилизации ----------
constexpr float DEF_SETPOINT      = 121.0f;  // °C
constexpr int   DEF_HOLD_MIN      = 20;      // минут выдержки
constexpr float SETPOINT_MIN      = 40.0f;   // пределы уставки из веб-UI
constexpr float SETPOINT_MAX      = 123.0f;
constexpr float HOLD_ENTER_DELTA  = 0.5f;    // вход в HOLD: |T − SP| ≤ Δ
constexpr int   HOLD_ENTER_STABLE = 30;      // …секунд стабильности подряд
constexpr float HOLD_PAUSE_DELTA  = 2.0f;    // пауза выдержки при T < SP − Δ
constexpr float OVERSHOOT_LIMIT   = 5.0f;    // авария: T > SP + 5
constexpr float HARD_LIMIT        = 125.0f;  // авария: T > 125 (программный предел)
constexpr uint32_t HEAT_TIMEOUT_S = 120UL * 60UL; // авария: нагрев дольше 2 ч
constexpr uint32_t LOG_PERIOD_S   = 5;       // период записи в журнал

// ---------- PID / время-пропорциональный выход (TPPWM) ----------
constexpr float PID_KP = 10.0f;    // % мощности на °C
constexpr float PID_KI = 0.15f;    // % на (°C·с)
constexpr float PID_KD = 30.0f;    // %·с на °C
constexpr uint32_t TTPWM_WINDOW_MS = 8000; // окно модуляции мощности
constexpr float PID_OUT_MAX = 100.0f;
constexpr float PID_OUT_MIN = 0.0f;

// ---------- Режим калибровки (CAL): постоянная мощность, контроль по манометру ----------
constexpr float    CAL_TMIN      = 95.0f;   // допустимые цели калибровки, °C
constexpr float    CAL_TMAX      = 123.0f;
constexpr uint32_t CAL_TIMEOUT_S = 40UL*60UL; // авария: калибровка дольше 40 мин
constexpr float    CAL_APPROACH   = 70.0f;   // % мощности на подходе (быстрый, не зависит от T)
constexpr float    CAL_HOLD_POWER = 25.0f;   // % после «Стабилизировать» (медленная стабилизация)
constexpr float    CAL_TALARM     = 138.0f;  // аварийный порог ПОКАЗАНИЯ в CAL: льготный запас
                                             // на враньё неоткалиброванного датчика (обычно ±15°).
                                             // Выше — даже врущий датчик не оправдание: стоп.

// ---------- Wi-Fi / сеть ----------
constexpr const char* AP_SSID   = "MCAC-Setup"; // точка доступа при отсутствии настроек
constexpr const char* HOSTNAME  = "mcac";       // http://mcac.local

// ---------- Версия ----------
constexpr const char* FW_VERSION = "0.1.0";
