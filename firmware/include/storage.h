#pragma once
#include <Preferences.h>
#include "config.h"

// Настройки, сохраняемые во флеш (NVS)
struct Settings {
  float setpoint  = DEF_SETPOINT; // °C
  int   holdMin   = DEF_HOLD_MIN; // минут
  float calOffset = 0.0f;         // °C, простой калибровочный сдвиг (когда calEn=false)
  float calB   = NTC_BETA;        // эффективный B — двухточечная калибровка по манометру
  float calR25 = NTC_R25;         // эффективный R25, Ом
  bool  calEn  = false;           // true: использовать calB/calR25 (offset игнорируется)
  float calR1  = NAN;             // снятые R двухточечной калибровки, Ом (переживают перезагрузку)
  float calR2  = NAN;
  float kp = PID_KP, ki = PID_KI, kd = PID_KD;
  char  wifiSsid[33] = {0};
  char  wifiPass[65] = {0};
};

class Storage {
public:
  void begin();
  void load();
  void save();
  Settings s;
private:
  Preferences _prefs;
};

extern Storage storage;
