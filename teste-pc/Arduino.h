// Dublê mínimo do core ESP32 Arduino para testar a lógica no PC.
#pragma once
#include <string>
#include <deque>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <cctype>
#include <cstdlib>
#include <algorithm>
#include <chrono>
#include <thread>
using std::min; using std::max;
#define ARDUINO_USB_MODE 1
#define CONFIG_BLUEDROID_ENABLED 1
#define HWCDC_SERIAL_IS_DEFINED 1  // o teste declara o próprio HWCDCSerial
#define OUTPUT 1
#define HIGH 1
#define LOW 0
inline uint32_t millis() { static auto t0 = std::chrono::steady_clock::now(); return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); }
inline void delay(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
extern int pinLevel[64];
inline void pinMode(int, int) {}
inline void digitalWrite(int p, int v) { pinLevel[p] = v; }
inline uint32_t analogReadMilliVolts(int) { return 1600; }  // 1,6 V no pino ≈ 12,27 V
class String {
  std::string s;
 public:
  String() {}
  String(const char *c) : s(c) {}
  String(char c) : s(1, c) {}
  String(const std::string &x) : s(x) {}
  size_t length() const { return s.size(); }
  const char *c_str() const { return s.c_str(); }
  char operator[](size_t i) const { return s[i]; }
  char &operator[](size_t i) { return s[i]; }
  bool startsWith(const char *p) const { return s.rfind(p, 0) == 0; }
  bool startsWith(const String &p) const { return s.rfind(p.s, 0) == 0; }
  String substring(size_t a) const { return a >= s.size() ? String() : String(s.substr(a)); }
  void remove(size_t i) { if (i < s.size()) s.erase(i); }
  void remove(size_t i, size_t n) { if (i < s.size()) s.erase(i, n); }
  int indexOf(char c) const { auto p = s.find(c); return p == std::string::npos ? -1 : (int)p; }
  long toInt() const { return atol(s.c_str()); }
  String &operator+=(const char *c) { s += c; return *this; }
  String &operator+=(char c) { s += c; return *this; }
  String operator+(const String &o) const { return String(s + o.s); }
  bool operator==(const char *c) const { return s == c; }
};
struct HWSerial {
  std::deque<char> in; std::string outBuf, late; uint32_t lateAt = 0;  // 'late' entra na fila só em lateAt
  void release() { if (!late.empty() && millis() >= lateAt) { for (char c : late) in.push_back(c); late.clear(); } }
  void begin(long = 0) {}
  void setTxTimeoutMs(uint32_t) {}
  int available() { release(); return in.size(); }
  int read() { release(); if (in.empty()) return -1; char c = in.front(); in.pop_front(); return (uint8_t)c; }
  void print(const char *c) { outBuf += c; }
};
extern HWSerial HWCDCSerial, Serial0;
