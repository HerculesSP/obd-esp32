// OBD-BR: adaptador OBD-II que fala como um ELM327 (BLE e USB), para ESP32-C6 ou ESP32-S3
// com transceptores SN65HVD230. Redes: HS-CAN (OBD 6/14) e MS-CAN da Ford (OBD 3/11, ATSPB), as duas
// ligadas ao mesmo tempo no C6 (ATMAB mostra o tráfego das duas).
//
// Arduino IDE: placa "ESP32C6 Dev Module" (ou "ESP32S3 Dev Module"), core ESP32 3.1 ou mais novo,
// No S3: Ferramentas → USB Mode: Hardware CDC and JTAG (padrão). Funciona pela porta USB nativa
// do chip (sempre ativa, aparece como /dev/ttyACM0 ou COMx), pela porta do CH343 (UART0, 38400) e por BLE (nome "OBD-BR", serviço FFF0: FFF1 notifica, FFF2 recebe).
//
// Comandos: subconjunto do ELM327 usado pelo app OBD Brasil, captura.py, Torque e similares,
// com controle de fluxo ISO-TP (respostas longas: VIN, calibração, modo 06) e ATCV (calibrar tensão).

#include <Arduino.h>
#include <Preferences.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#ifdef CONFIG_BLUEDROID_ENABLED
#include <BLE2902.h>
#endif
#include "driver/twai.h"

// ---- Pinos (nanoESP32-C6; no S3 os mesmos servem) ----
#define HS_TX 4      // transceptor 1 → OBD 6 (CANH) / 14 (CANL)
#define HS_RX 5
#define MS_TX 22     // transceptor 2 (do lado do TX/RX da placa) → OBD 3 (CANH) / 11 (CANL)
#define MS_RX 23
#define VBAT_PIN 0   // divisor 100k (do +12 V) / 15k (ao GND); só GPIO0–6 têm ADC no C6
#define LED_TX 10    // LED externo: acende ao transmitir na CAN (GPIO → 330 Ω → LED → GND)
#define VBAT_DIV ((100.0f + 15.0f) / 15.0f)

#define VERSION "ELM327 v1.5"  // versão que os apps esperam; o ATI do adaptador real
#define DEVICE "OBD-BR ESP32"

// ---- Estado (ATZ/ATD voltam para estes valores) ----
struct Cfg {
  bool echo = true, lf = false, spaces = true, headers = false, caf = true, adaptive = true, fc = true;
  char proto = '0';            // escolhido: '0' auto, '6'..'9' CAN OBD, 'B' MS-CAN Ford
  char hint = 0;               // ATSPAx: protocolo a tentar primeiro na busca
  char active = 0;             // protocolo conectado agora (0 = nenhum)
  uint32_t hdr = 0; int hdrDigits = 0;   // ATSH
  uint8_t cp = 0x18;           // ATCP (prioridade do cabeçalho 29 bits)
  bool craSet = false; uint32_t craVal = 0, craMask = 0;
  bool fcHdrSet = false; uint32_t fcHdr = 0;
  uint16_t timeoutMs = 200;    // ATST (x4 ms)
} cfg;

Preferences prefs;
float vcal = 1.0f;             // ATCV

// ---- Entrada e saída: USB nativo, UART0 (CH343) e BLE ----
// USB nativo pelo HWCDCSerial: existe com ou sem "USB CDC On Boot" (com ele desligado, Serial seria a UART).
#if !ARDUINO_USB_MODE
#error "Use USB Mode: Hardware CDC and JTAG (o USB nativo deste firmware é o CDC de hardware do chip)"
#endif
#if !HWCDC_SERIAL_IS_DEFINED  // core 3.3+: o objeto só existe com "USB CDC On Boot" ligado
HWCDC HWCDCSerial;
#endif
#define USBP HWCDCSerial
#define UARTP Serial0
enum Src { SRC_USB, SRC_UART, SRC_BLE };
Src src = SRC_USB;
QueueHandle_t bleQ;
BLECharacteristic *bleTx;
volatile bool bleConn = false;
String bleOut;
bool spy = false;  // ATSPY1: copia no USB os comandos e respostas do BLE e da UART (ver o que um app pede)

class SrvCb : public BLEServerCallbacks {
  void onConnect(BLEServer *) override { bleConn = true; }
  void onDisconnect(BLEServer *s) override { bleConn = false; s->startAdvertising(); }
};
class RxCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *c) override {
    String v = c->getValue();
    for (size_t i = 0; i < v.length(); i++) { char ch = v[i]; xQueueSend(bleQ, &ch, 0); }
  }
};

void bleFlush(bool all) {  // MTU padrão do BLE: 20 bytes por notificação
  while (bleOut.length() >= 20 || (all && bleOut.length())) {
    size_t k = min((size_t)20, (size_t)bleOut.length());
    if (bleConn) { bleTx->setValue((uint8_t *)bleOut.c_str(), k); bleTx->notify(); delay(2); }
    bleOut.remove(0, k);
  }
}

void out(const char *s) {
  if (spy && src != SRC_USB) USBP.print(s);
  if (src == SRC_USB) USBP.print(s);
  else if (src == SRC_UART) UARTP.print(s);
  else { bleOut += s; bleFlush(false); }
}
void nl() { out(cfg.lf ? "\r\n" : "\r"); if (src == SRC_BLE) bleFlush(true); }
void line(const char *s) { out(s); nl(); }
void prompt() { out(">"); if (src == SRC_BLE) bleFlush(true); }

int readAny() {
  if (USBP.available()) { src = SRC_USB; return USBP.read(); }
  if (UARTP.available()) { src = SRC_UART; return UARTP.read(); }
  char c;
  if (xQueueReceive(bleQ, &c, 0)) { src = SRC_BLE; return (uint8_t)c; }
  return -1;
}
bool inputWaiting() {
  return USBP.available() || UARTP.available() || uxQueueMessagesWaiting(bleQ);
}

// ---- Hex ----
int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
bool parseHex(const String &s, uint32_t &v) {
  v = 0;
  if (!s.length() || s.length() > 8) return false;
  for (size_t i = 0; i < s.length(); i++) { int h = hexv(s[i]); if (h < 0) return false; v = v << 4 | h; }
  return true;
}
bool allHex(const String &s) { for (size_t i = 0; i < s.length(); i++) if (hexv(s[i]) < 0) return false; return s.length() > 0; }
void hexb(uint8_t b) { char t[4]; snprintf(t, sizeof t, cfg.spaces ? "%02X " : "%02X", b); out(t); }

// ---- CAN (TWAI) ----
// Duas redes ao mesmo tempo (C6 tem 2 controladores): a rede escolhida pelo protocolo fica em modo normal
// (envia pedidos); a outra fica só escutando (LISTEN_ONLY: não envia nem confirma quadros, então não
// atrapalha a rede mesmo que ela não seja CAN 125k). No S3 (1 controlador) só a rede escolhida liga.
#include "soc/soc_caps.h"
bool is29(char p) { return p == '7' || p == '9'; }
int kbps(char p) { return p == 'B' ? 125 : (p == '8' || p == '9') ? 250 : 500; }
bool isCanProto(char p) { return (p >= '6' && p <= '9') || p == 'B'; }

struct Bus { const char *name; int tx, rx, key; twai_handle_t h; };
Bus buses[2] = { { "HS", HS_TX, HS_RX, 0, nullptr }, { "MS", MS_TX, MS_RX, 0, nullptr } };
int sel = 0;          // rede dos pedidos: 0 = HS-CAN, 1 = MS-CAN
int hsKbps = 500;     // velocidade da HS-CAN para quando ela fica só escutando
int ctrlOf(int b) { return SOC_TWAI_CONTROLLER_NUM > 1 ? b : 0; }
twai_handle_t H() { return buses[sel].h; }
bool running() { return buses[sel].key != 0; }

void idleTx() {  // transceptor sem driver: TX em recessivo (alto) para não perturbar aquela rede
  for (auto &x : buses) if (!x.key) { pinMode(x.tx, OUTPUT); digitalWrite(x.tx, HIGH); }
}

void busStop(int b) {
  Bus &x = buses[b];
  if (!x.key) return;
  twai_stop_v2(x.h); twai_driver_uninstall_v2(x.h);
  x.key = 0; x.h = nullptr;
  idleTx();
}

bool busStart(int b, int rate, bool listen) {
  Bus &x = buses[b];
  int key = rate * 2 + listen;
  if (x.key == key) return true;
  busStop(b);
  for (int o = 0; o < 2; o++) if (o != b && ctrlOf(o) == ctrlOf(b)) busStop(o);  // S3: um controlador só
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)x.tx, (gpio_num_t)x.rx, listen ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL);
  g.controller_id = ctrlOf(b);
  g.rx_queue_len = 64; g.tx_queue_len = 8;
  twai_timing_config_t t500 = TWAI_TIMING_CONFIG_500KBITS(), t250 = TWAI_TIMING_CONFIG_250KBITS(), t125 = TWAI_TIMING_CONFIG_125KBITS();
  twai_timing_config_t t = rate == 500 ? t500 : rate == 250 ? t250 : t125;
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install_v2(&g, &t, &f, &x.h) != ESP_OK) return false;
  if (twai_start_v2(x.h) != ESP_OK) { twai_driver_uninstall_v2(x.h); x.h = nullptr; return false; }
  x.key = key;
  return true;
}

void canStop() { busStop(0); busStop(1); }

// Liga a rede do protocolo p para pedidos e, havendo 2º controlador, a outra só escutando.
bool canStart(char p) {
  sel = p == 'B' ? 1 : 0;
  if (!sel) hsKbps = kbps(p);
  if (!busStart(sel, kbps(p), false)) return false;
  if (SOC_TWAI_CONTROLLER_NUM > 1) busStart(1 - sel, sel ? hsKbps : 125, true);
  return true;
}

void canHealth() {  // bus-off: recupera e religa
  twai_status_info_t s;
  if (!running() || twai_get_status_info_v2(H(), &s) != ESP_OK) return;
  if (s.state == TWAI_STATE_BUS_OFF) {
    twai_initiate_recovery_v2(H());
    for (uint32_t t0 = millis(); millis() - t0 < 300 && twai_get_status_info_v2(H(), &s) == ESP_OK && s.state != TWAI_STATE_STOPPED;) delay(5);
  }
  if (s.state == TWAI_STATE_STOPPED) twai_start_v2(H());
}

uint32_t ledAt = 0;  // quando o LED de transmissão acendeu (0 = apagado)
void ledTick() { if (ledAt && millis() - ledAt > 30) { digitalWrite(LED_TX, LOW); ledAt = 0; } }  // pisca curto

bool canSend(uint32_t id, bool ext, const uint8_t *d, int n, bool singleShot = false) {
  digitalWrite(LED_TX, HIGH); ledAt = millis() | 1;
  twai_message_t m = {};
  m.identifier = id; m.extd = ext; m.ss = singleShot;
  m.data_length_code = 8;  // ISO 15765-4: quadro de 8 bytes, completado com 00
  memcpy(m.data, d, min(n, 8));
  return twai_transmit_v2(H(), &m, pdMS_TO_TICKS(50)) == ESP_OK;
}

// Cabeçalho de envio e filtro de resposta (com ATSH/ATCRA ou o padrão OBD).
uint32_t txId() {
  bool e = is29(cfg.active);
  if (!cfg.hdrDigits) return e ? 0x18DB33F1 : 0x7DF;
  if (!e) return cfg.hdr & 0x7FF;
  return cfg.hdrDigits == 8 ? cfg.hdr : ((uint32_t)cfg.cp << 24 | (cfg.hdr & 0xFFFFFF));
}
uint32_t swapLow(uint32_t id) { return (id & 0xFFFF0000) | (id & 0xFF) << 8 | (id >> 8 & 0xFF); }  // 18DA10F1 <-> 18DAF110
bool functional(uint32_t tx) { return tx == 0x7DF || (tx & 0xFFFF00) == 0xDB3300; }

bool accept(const twai_message_t &m, uint32_t tx) {
  if (m.extd != is29(cfg.active)) return false;
  uint32_t id = m.identifier;
  if (cfg.craSet) return (id & cfg.craMask) == cfg.craVal;
  if (!m.extd) return tx == 0x7DF ? id >= 0x7E8 && id <= 0x7EF : id == tx + 8;
  if (functional(tx)) return (id & 0xFFFF00) == 0xDAF100;
  return id == swapLow(tx);
}
uint32_t fcId(uint32_t rid, bool ext) { return cfg.fcHdrSet ? cfg.fcHdr : ext ? swapLow(rid) : rid - 8; }

void printHeader(const twai_message_t &m) {
  if (m.extd) { for (int i = 3; i >= 0; i--) hexb(m.identifier >> (8 * i)); return; }
  char t[8]; snprintf(t, sizeof t, cfg.spaces ? "%03lX " : "%03lX", (unsigned long)m.identifier); out(t);
}
void printRaw(const twai_message_t &m) {
  if (cfg.headers) printHeader(m);
  for (int i = 0; i < m.data_length_code; i++) hexb(m.data[i]);
  nl();
}

// ---- ISO-TP ----
bool waitFc(uint32_t tx, uint8_t &bs, uint8_t &st) {
  twai_message_t m;
  for (uint32_t t0 = millis(); millis() - t0 < 1000;) {
    if (twai_receive_v2(H(), &m, pdMS_TO_TICKS(10)) != ESP_OK || !accept(m, tx) || (m.data[0] & 0xF0) != 0x30) continue;
    if (m.data[0] == 0x31) { t0 = millis(); continue; }  // aguarde
    if (m.data[0] != 0x30) return false;                  // overflow
    bs = m.data[1]; st = m.data[2];
    return true;
  }
  return false;
}

bool isoSend(uint32_t tx, bool ext, const uint8_t *d, int n) {
  uint8_t f[8] = {};
  if (!cfg.caf) return canSend(tx, ext, d, n);  // CAF0: bytes exatamente como enviados (com PCI)
  if (n <= 7) { f[0] = n; memcpy(f + 1, d, n); return canSend(tx, ext, f, n + 1); }
  f[0] = 0x10 | n >> 8; f[1] = n & 0xFF; memcpy(f + 2, d, 6);
  uint8_t bs, st;
  if (!canSend(tx, ext, f, 8) || !waitFc(tx, bs, st)) return false;
  for (int pos = 6, sn = 1, inBlock = 0; pos < n;) {
    int k = min(7, n - pos);
    memset(f, 0, 8); f[0] = 0x20 | (sn++ & 0xF); memcpy(f + 1, d + pos, k);
    if (!canSend(tx, ext, f, k + 1)) return false;
    pos += k;
    if (st && st <= 0x7F) delay(st); else if (st) delay(1);
    if (bs && ++inBlock == bs && pos < n) { inBlock = 0; if (!waitFc(tx, bs, st)) return false; }
  }
  return true;
}

struct Rx { uint32_t id; uint16_t len, got; uint8_t idx; bool on; } rxs[4];

// Imprime um quadro recebido. Retorna 1 = mensagem completa, 2 = "aguarde" (7F xx 78), 0 = parcial.
int handleFrame(const twai_message_t &m) {
  const uint8_t *d = m.data;
  if (!cfg.caf) { printRaw(m); return 1; }
  int pci = d[0] >> 4;
  if (pci == 0) {
    int L = d[0] & 0xF;
    if (!L || L > 7) return 0;
    if (cfg.headers) printRaw(m);
    else { for (int i = 1; i <= L; i++) hexb(d[i]); nl(); }
    return L >= 3 && d[1] == 0x7F && d[3] == 0x78 ? 2 : 1;
  }
  if (pci == 1) {
    Rx *r = nullptr;
    for (auto &x : rxs) if (!x.on || x.id == m.identifier) { r = &x; break; }
    if (!r) r = &rxs[0];
    *r = { m.identifier, (uint16_t)((d[0] & 0xF) << 8 | d[1]), 6, 1, true };
    if (cfg.fc) { const uint8_t fc[3] = { 0x30, 0x00, 0x00 }; canSend(fcId(m.identifier, m.extd), m.extd, fc, 3); }
    if (cfg.headers) printRaw(m);
    else {
      char t[8]; snprintf(t, sizeof t, "%03X", r->len); line(t);
      out(cfg.spaces ? "0: " : "0:");
      for (int i = 2; i < 8; i++) hexb(d[i]);
      nl();
    }
    return 0;
  }
  if (pci == 2) {
    for (auto &r : rxs) {
      if (!r.on || r.id != m.identifier) continue;
      int k = min(7, r.len - r.got);
      if (cfg.headers) printRaw(m);
      else {
        char t[6]; snprintf(t, sizeof t, cfg.spaces ? "%X: " : "%X:", r.idx++ & 0xF); out(t);
        for (int i = 1; i <= k; i++) hexb(d[i]);
        nl();
      }
      r.got += k;
      if (r.got >= r.len) { r.on = false; return 1; }
      return 0;
    }
  }
  return 0;
}

// ---- Conexão (busca automática como o ELM: 0100 em cada protocolo CAN) ----
bool probe(char p) {
  if (!canStart(p)) return false;
  cfg.active = p;
  uint32_t tx = txId();
  const uint8_t q[3] = { 0x02, 0x01, 0x00 };
  twai_clear_receive_queue_v2(H());
  if (canSend(tx, is29(p), q, 3, true)) {
    twai_message_t m;
    for (uint32_t t0 = millis(); millis() - t0 < 300;)
      if (twai_receive_v2(H(), &m, pdMS_TO_TICKS(10)) == ESP_OK && accept(m, tx) && m.data[1] == 0x41 && m.data[2] == 0x00) return true;
  }
  cfg.active = 0;
  return false;
}

bool connect() {
  if (cfg.active) return true;
  if (cfg.proto != '0') {
    if (!isCanProto(cfg.proto) || !canStart(cfg.proto)) return false;
    cfg.active = cfg.proto;
    return true;
  }
  line("SEARCHING...");
  String order = "6789";
  if (cfg.hint && order.indexOf(cfg.hint) >= 0) { order.remove(order.indexOf(cfg.hint), 1); order = String(cfg.hint) + order; }
  for (size_t i = 0; i < order.length(); i++) if (probe(order[i])) return true;
  canStop();
  return false;
}

void obdRequest(String hex) {
  int expect = 0;  // dígito final opcional: nº de respostas esperadas (ex.: 010C1)
  if (hex.length() % 2) { expect = hexv(hex[hex.length() - 1]); hex.remove(hex.length() - 1); }
  int n = hex.length() / 2;
  if (!n || n > 128) { line("?"); return; }
  uint8_t req[128];
  for (int i = 0; i < n; i++) req[i] = hexv(hex[2 * i]) << 4 | hexv(hex[2 * i + 1]);
  if (!connect()) { line("UNABLE TO CONNECT"); return; }
  canHealth();
  uint32_t tx = txId();
  bool ext = is29(cfg.active), fn = functional(tx) && !cfg.craSet;
  twai_clear_receive_queue_v2(H());
  for (auto &r : rxs) r.on = false;
  if (!isoSend(tx, ext, req, n)) { line("CAN ERROR"); return; }

  // Espera ATST pela 1ª resposta; depois, com AT1, só o tempo de outro módulo responder (P2 = 50 ms).
  int msgs = 0; bool any = false;
  uint32_t deadline = millis() + cfg.timeoutMs;
  twai_message_t m;
  while ((int32_t)(deadline - millis()) > 0) {
    ledTick();  // apaga durante a espera, para piscar a cada envio
    if (twai_receive_v2(H(), &m, pdMS_TO_TICKS(5)) != ESP_OK || !accept(m, tx)) continue;
    any = true;
    int r = handleFrame(m);
    if (r == 2) { deadline = millis() + 5000; continue; }  // módulo pediu para aguardar
    deadline = millis() + cfg.timeoutMs;
    if (r == 1) {
      if (expect && ++msgs >= expect) break;
      if (!fn) deadline = millis() + 5;
      else if (cfg.adaptive) deadline = millis() + 50;
    }
  }
  if (any) return;
  twai_status_info_t s;
  if (twai_get_status_info_v2(H(), &s) == ESP_OK && s.msgs_to_tx) { twai_stop_v2(H()); twai_start_v2(H()); }  // sem ACK: aborta a retransmissão
  line("NO DATA");
}

// ATMA: tráfego da rede escolhida (formato ELM). ATMAB: as duas redes, cada linha com "HS " ou "MS ".
// Para até chegar qualquer caractere.
void monitorAll(bool both) {
  if (!cfg.active && !connect()) { line("UNABLE TO CONNECT"); return; }
  twai_message_t m;
  while (!inputWaiting()) {
    bool got = false;
    for (int b = 0; b < 2; b++) {
      if (!buses[b].key || (!both && b != sel) || twai_receive_v2(buses[b].h, &m, 0) != ESP_OK) continue;
      if (both) { out(buses[b].name); out(" "); }
      printRaw(m);
      got = true;
    }
    if (!got) delay(1);
  }
  readAny();  // consome o caractere que interrompeu
  line("STOPPED");
}

// ---- Tensão ----
float vRaw() {
  uint32_t s = 0;
  for (int i = 0; i < 16; i++) s += analogReadMilliVolts(VBAT_PIN);
  return s / 16 / 1000.0f * VBAT_DIV;
}

// ---- Comandos AT ----
const char *protoName(char p) {
  switch (p) {
    case '6': return "ISO 15765-4 (CAN 11/500)";
    case '7': return "ISO 15765-4 (CAN 29/500)";
    case '8': return "ISO 15765-4 (CAN 11/250)";
    case '9': return "ISO 15765-4 (CAN 29/250)";
    case 'B': return "MS-CAN FORD (CAN 11/125)";
    case '0': return "AUTO";
    default: return "NAO SUPORTADO (SO CAN)";
  }
}

void setProto(const String &a) {
  canStop();
  cfg.active = 0; cfg.hint = 0;
  if (a.length() == 2 && a[0] == 'A') { cfg.proto = '0'; cfg.hint = a[1]; }
  else cfg.proto = a.length() ? a[a.length() - 1] : '0';
}

void at(const String &c) {
  auto flag = [&](const char *name, bool &v) {
    size_t l = strlen(name);
    if (c.length() == l + 1 && c.startsWith(name) && (c[l] == '0' || c[l] == '1')) { v = c[l] == '1'; line("OK"); return true; }
    return false;
  };
  if (c == "Z" || c == "WS") { canStop(); cfg = Cfg(); out("\r\r"); line(VERSION); return; }
  if (c == "D") { canStop(); cfg = Cfg(); line("OK"); return; }
  if (c == "I") { line(VERSION); return; }
  if (c == "@1") { line(DEVICE); return; }
  if (flag("E", cfg.echo) || flag("L", cfg.lf) || flag("S", cfg.spaces) || flag("H", cfg.headers) ||
      flag("CAF", cfg.caf) || flag("CFC", cfg.fc) || flag("SPY", spy)) return;
  if (c.length() == 3 && c.startsWith("AT") && c[2] >= '0' && c[2] <= '2') { cfg.adaptive = c[2] != '0'; line("OK"); return; }
  if (c.startsWith("SP") || c.startsWith("TP")) { setProto(c.substring(2)); line("OK"); return; }
  if (c == "DP") {
    if (!cfg.active) line(protoName(cfg.proto));
    else { if (cfg.proto == '0') out("AUTO, "); line(protoName(cfg.active)); }
    return;
  }
  if (c == "DPN") {
    char t[3] = { 0 };
    if (cfg.proto == '0') { t[0] = 'A'; t[1] = cfg.active ? cfg.active : '0'; } else t[0] = cfg.proto;
    line(t); return;
  }
  if (c.startsWith("SH")) {
    String h = c.substring(2); uint32_t v;
    if ((h.length() == 3 || h.length() == 6 || h.length() == 8) && parseHex(h, v)) { cfg.hdr = v; cfg.hdrDigits = h.length(); line("OK"); }
    else line("?");
    return;
  }
  if (c.startsWith("CP")) { uint32_t v; if (parseHex(c.substring(2), v)) { cfg.cp = v & 0x1F; line("OK"); } else line("?"); return; }
  if (c == "AR" || c == "CRA") { cfg.craSet = false; line("OK"); return; }
  if (c.startsWith("CRA")) {  // X = qualquer dígito (ex.: ATCRA 7EX)
    String h = c.substring(3);
    if (h.length() != 3 && h.length() != 8) { line("?"); return; }
    uint32_t v = 0, mk = 0;
    for (size_t i = 0; i < h.length(); i++) { char ch = h[i]; v <<= 4; mk <<= 4; if (ch == 'X') continue; int x = hexv(ch); if (x < 0) { line("?"); return; } v |= x; mk |= 0xF; }
    cfg.craVal = v; cfg.craMask = mk; cfg.craSet = true; line("OK"); return;
  }
  if (c.startsWith("FCSH")) { uint32_t v; if (parseHex(c.substring(4), v)) { cfg.fcHdr = v; cfg.fcHdrSet = true; line("OK"); } else line("?"); return; }
  if (c.startsWith("ST")) { uint32_t v; if (parseHex(c.substring(2), v)) { cfg.timeoutMs = v ? v * 4 : 200; line("OK"); } else line("?"); return; }
  if (c == "RV") { char t[12]; snprintf(t, sizeof t, "%.1fV", vRaw() * vcal); line(t); return; }
  if (c.startsWith("CV") && c.length() == 6) {  // ATCV 1260 = a bateria está em 12,60 V agora
    long want = c.substring(2).toInt(); float raw = vRaw();
    if (want == 0) vcal = 1.0f;
    else if (raw > 1.0f) vcal = want / 100.0f / raw;
    else { line("?"); return; }
    prefs.putFloat("vcal", vcal); line("OK"); return;
  }
  if (c == "PC") { canStop(); cfg.active = 0; line("OK"); return; }
  if (c == "MA") { monitorAll(false); return; }
  if (c == "MAB") { monitorAll(true); return; }
  if (c == "CS") {  // contadores de erro de cada rede ligada
    bool any = false;
    for (auto &x : buses) {
      twai_status_info_t st; char t[40];
      if (!x.key || twai_get_status_info_v2(x.h, &st) != ESP_OK) continue;
      snprintf(t, sizeof t, "%s%s T:%02lX R:%02lX", x.name, x.key & 1 ? "(escuta)" : "", (unsigned long)st.tx_error_counter, (unsigned long)st.rx_error_counter);
      line(t); any = true;
    }
    if (!any) line("CAN PARADO");
    return;
  }
  // Aceitos sem efeito (K-line, formatação e filtros que este adaptador não precisa).
  static const char *ignore[] = { "AL", "NL", "BI", "CF", "CM", "CSM", "IB", "KW", "SW", "WM", "SI", "FI", "M0", "M1",
                                  "R0", "R1", "V0", "V1", "D0", "D1", "JE", "JS", "JHF", "FCSD", "FCSM", "CEA", "SS", "PP" };
  for (auto p : ignore) if (c.startsWith(p)) { line("OK"); return; }
  line("?");
}

// ---- Laço principal ----
String cmd, lastCmd;

void process(String c) {
  if (!c.length()) c = lastCmd;  // linha vazia repete o último comando (como o ELM)
  else lastCmd = c;
  if (spy && src != SRC_USB) { USBP.print(src == SRC_BLE ? "\r\nBLE< " : "\r\nUART< "); USBP.print(c.c_str()); USBP.print("\r\n"); }
  if (!c.length()) { prompt(); return; }
  if (c.startsWith("AT")) at(c.substring(2));
  else if (allHex(c)) obdRequest(c);
  else line("?");
  nl(); prompt();
}

void setup() {
  idleTx();
  pinMode(LED_TX, OUTPUT);
  USBP.setTxTimeoutMs(50);  // se o PC fechar a porta no meio, não trava esperando
  USBP.begin();
  UARTP.begin(38400);
  prefs.begin("obd", false);
  vcal = prefs.getFloat("vcal", 1.0f);

  bleQ = xQueueCreate(512, 1);
  BLEDevice::init("OBD-BR");
  BLEServer *srv = BLEDevice::createServer();
  srv->setCallbacks(new SrvCb());
  BLEService *svc = srv->createService(BLEUUID((uint16_t)0xFFF0));
  bleTx = svc->createCharacteristic(BLEUUID((uint16_t)0xFFF1), BLECharacteristic::PROPERTY_NOTIFY | BLECharacteristic::PROPERTY_READ);
#ifdef CONFIG_BLUEDROID_ENABLED
  bleTx->addDescriptor(new BLE2902());
#endif
  BLECharacteristic *rx = svc->createCharacteristic(BLEUUID((uint16_t)0xFFF2), BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rx->setCallbacks(new RxCb());
  svc->start();
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(BLEUUID((uint16_t)0xFFF0));
  adv->setScanResponse(true);
  BLEDevice::startAdvertising();
}

void loop() {
  int c;
  while ((c = readAny()) >= 0) {
    if (c == '\r') {
      if (cfg.echo) { out(cmd.c_str()); out("\r"); }
      process(cmd);
      cmd = "";
    } else if (c > ' ' && cmd.length() < 300) cmd += (char)toupper(c);  // ignora espaços, \n e controles
  }
  ledTick();
  delay(1);
}
