// Simulador de central (ECU) para testar o adaptador OBD-BR na bancada, sem o carro.
// ESP32-S3 + 1 transceptor SN65HVD230 (este COM o resistor 120 Ω: a bancada precisa de terminação).
// O S3 tem 1 controlador CAN, então simula uma rede por vez. Monitor Serial (USB nativo), uma letra:
//   h = HS-CAN 500k, motor (7DF/7E0 → 7E8)    m = MS-CAN 125k, painel Ford (720 → 728)
//   d = acende de novo a falha P0301 (o modo 04 apaga)
// Responde: 01 (PIDs 00 04 05 0C 0D 0F 11), 03, 04, 09 00/02 (VIN, em vários quadros), 3E, 10,
// e no painel 22DE00 / 2EDE00 (As-Built, ida e volta em vários quadros). Manda 0x201 (HS) ou 0x420 (MS)
// a cada 100 ms com a rotação, para o ATMA ter o que mostrar.
// Arduino IDE: "ESP32S3 Dev Module", core ESP32 3.1+, USB Mode: Hardware CDC and JTAG (padrão).

#include <Arduino.h>
#include "driver/twai.h"

#if !ARDUINO_USB_MODE
#error "Use USB Mode: Hardware CDC and JTAG"
#endif

#define CAN_TX 4   // → CTX do SN65HVD230
#define CAN_RX 5   // → CRX

twai_handle_t h = nullptr;
bool ms = false;                 // false = HS-CAN (motor), true = MS-CAN (painel)
uint16_t rpm = 800;
bool dtc = true;                 // P0301 guardada até o modo 04 apagar
uint8_t asBuilt[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};  // DE00 do painel; 2EDE00 grava aqui
const char VIN[] = "9BFSIMULADOR12345";
uint8_t req[64];
int reqLen = 0, reqGot = 0;      // pedido longo (vários quadros) chegando

void say(const char *s) { HWCDCSerial.print(s); }

void start(bool m) {
  if (h) { twai_stop_v2(h); twai_driver_uninstall_v2(h); h = nullptr; }
  ms = m; reqGot = 0;
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)CAN_TX, (gpio_num_t)CAN_RX, TWAI_MODE_NORMAL);
  g.tx_queue_len = 20; g.rx_queue_len = 20;
  twai_timing_config_t t500 = TWAI_TIMING_CONFIG_500KBITS(), t125 = TWAI_TIMING_CONFIG_125KBITS();
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install_v2(&g, ms ? &t125 : &t500, &f, &h) != ESP_OK) { h = nullptr; say("erro ao ligar o CAN\r\n"); return; }
  twai_start_v2(h);
  say(ms ? "MS-CAN 125k: painel 720 -> 728\r\n" : "HS-CAN 500k: motor 7DF/7E0 -> 7E8\r\n");
}

void tx(uint32_t id, const uint8_t *d) {
  twai_message_t m = {};
  m.identifier = id; m.data_length_code = 8; memcpy(m.data, d, 8);
  twai_transmit_v2(h, &m, pdMS_TO_TICKS(10));
}

// Resposta ISO-TP: quadro único, ou primeiro quadro + controle de fluxo do adaptador + consecutivos.
void reply(uint32_t id, const uint8_t *r, int n) {
  uint8_t f[8];
  memset(f, 0xAA, 8);
  if (n <= 7) { f[0] = n; memcpy(f + 1, r, n); tx(id, f); return; }
  f[0] = 0x10 | n >> 8; f[1] = n; memcpy(f + 2, r, 6); tx(id, f);
  int pos = 6, sn = 1, left = 0, st = 0;
  while (pos < n) {
    if (left == 0) {                          // espera o 30 BS STmin, que chega no ID de pedido (resposta − 8)
      twai_message_t m;
      for (uint32_t t0 = millis();;) {
        if (millis() - t0 > 1000) return;     // sem controle de fluxo: desiste, como uma central real
        if (twai_receive_v2(h, &m, pdMS_TO_TICKS(10)) != ESP_OK || m.identifier != id - 8 || (m.data[0] & 0xF0) != 0x30) continue;
        if (m.data[0] == 0x30) break;
        if (m.data[0] != 0x31) return;        // 32 = estouro: desiste
        t0 = millis();                        // 31 = aguarde
      }
      left = m.data[1] ? m.data[1] : -1;      // BS 0 = manda tudo sem novo controle de fluxo
      st = m.data[2] <= 0x7F ? m.data[2] : 1; // STmin em ms (F1–F9 são µs: arredonda para 1 ms)
    }
    memset(f, 0xAA, 8);
    f[0] = 0x20 | (sn++ & 0xF);
    int k = min(7, n - pos);
    memcpy(f + 1, r + pos, k); pos += k;
    tx(id, f);
    if (left > 0) left--;
    if (st) delay(st);
  }
}

void neg(uint32_t rid, uint8_t s, uint8_t code, bool func) {
  if (func) return;                           // pedido para todos (7DF): quem não sabe fica quieto
  uint8_t r[] = {0x7F, s, code};
  reply(rid, r, 3);
}

void answer(uint32_t rid, const uint8_t *q, int n, bool func) {
  uint8_t r[64];
  int k = 0;
  uint8_t s = q[0];
  r[k++] = s + 0x40;
  if (s == 0x3E) r[k++] = 0;                                        // tester present
  else if (s == 0x10 && n >= 2) { r[k++] = q[1]; r[k++] = 0; r[k++] = 0x32; r[k++] = 0x01; r[k++] = 0xF4; }  // sessão
  else if (!ms && s == 0x01 && n >= 2) {
    r[k++] = q[1];
    switch (q[1]) {
      case 0x00: r[k++] = 0x18; r[k++] = 0x1A; r[k++] = 0x80; r[k++] = 0x00; break;  // PIDs 04 05 0C 0D 0F 11
      case 0x04: r[k++] = 0x40; break;                              // carga 25 %
      case 0x05: r[k++] = 90 + 40; break;                           // água 90 °C
      case 0x0C: r[k++] = rpm * 4 >> 8; r[k++] = rpm * 4 & 0xFF; break;
      case 0x0D: r[k++] = (rpm - 800) / 30; break;                  // velocidade acompanha a rotação
      case 0x0F: r[k++] = 25 + 40; break;                           // ar 25 °C
      case 0x11: r[k++] = 0x20; break;                              // borboleta 12 %
      default: return;                                              // PID sem suporte: quieta (NO DATA)
    }
  }
  else if (!ms && s == 0x03) { if (dtc) { r[k++] = 1; r[k++] = 0x03; r[k++] = 0x01; } else r[k++] = 0; }  // P0301
  else if (!ms && s == 0x04) dtc = false;
  else if (!ms && s == 0x09 && n >= 2 && q[1] == 0x00) { r[k++] = 0; r[k++] = 0x40; r[k++] = 0; r[k++] = 0; r[k++] = 0; }
  else if (!ms && s == 0x09 && n >= 2 && q[1] == 0x02) { r[k++] = 2; r[k++] = 1; memcpy(r + k, VIN, 17); k += 17; }
  else if (ms && s == 0x22 && n >= 3 && q[1] == 0xDE && q[2] == 0x00) { r[k++] = 0xDE; r[k++] = 0; memcpy(r + k, asBuilt, 10); k += 10; }
  else if (ms && s == 0x2E && n == 13 && q[1] == 0xDE && q[2] == 0x00) { memcpy(asBuilt, q + 3, 10); r[k++] = 0xDE; r[k++] = 0; }
  else if (s == 0x22 || s == 0x2E) return neg(rid, s, 0x31, func);  // DID que não existe
  else return neg(rid, s, 0x11, func);                              // serviço sem suporte
  reply(rid, r, k);
}

void setup() {
  HWCDCSerial.begin();
  start(false);
}

void loop() {
  while (HWCDCSerial.available()) {
    char c = HWCDCSerial.read() | 0x20;       // minúscula
    if (c == 'h') start(false);
    if (c == 'm') start(true);
    if (c == 'd') { dtc = true; say("falha P0301 acesa\r\n"); }
  }
  if (!h) return;

  static uint32_t last = 0;
  if (millis() - last >= 100) {
    last = millis();
    rpm = 800 + millis() / 10 % 2200;         // sobe de 800 a 3000 rpm em ~22 s e recomeça
    uint8_t f[8] = {(uint8_t)(rpm >> 8), (uint8_t)rpm, 0, 0, 0, 0, 0, 0};
    tx(ms ? 0x420 : 0x201, f);
    twai_status_info_t s;                     // volta sozinho do bus-off (fio solto, adaptador desligado)
    if (twai_get_status_info_v2(h, &s) == ESP_OK) {
      if (s.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery_v2(h);
      else if (s.state == TWAI_STATE_STOPPED) twai_start_v2(h);
    }
  }

  twai_message_t m;
  if (twai_receive_v2(h, &m, pdMS_TO_TICKS(5)) != ESP_OK || m.extd) return;
  uint32_t id = m.identifier, rid;
  if (!ms && (id == 0x7DF || id == 0x7E0)) rid = 0x7E8;
  else if (ms && id == 0x720) rid = 0x728;
  else return;
  const uint8_t *d = m.data;
  int pci = d[0] >> 4;
  if (pci == 0 && d[0] >= 1 && d[0] <= 7) answer(rid, d + 1, d[0], id == 0x7DF);
  else if (pci == 1 && id != 0x7DF) {         // primeiro quadro de um pedido longo
    reqLen = (d[0] & 0xF) << 8 | d[1]; reqGot = 0;
    if (reqLen < 8 || reqLen > (int)sizeof req) return;
    memcpy(req, d + 2, 6); reqGot = 6;
    uint8_t fc[8] = {0x30, 0, 0, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA};  // pode mandar tudo, sem intervalo
    tx(rid, fc);
  } else if (pci == 2 && reqGot) {            // ponytail: não confere o número de sequência
    int k = min(7, reqLen - reqGot);
    memcpy(req + reqGot, d + 1, k); reqGot += k;
    if (reqGot >= reqLen) { reqGot = 0; answer(rid, req, reqLen, false); }
  }
}
