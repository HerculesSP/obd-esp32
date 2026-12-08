#include "../obd-esp32.ino"
#include <vector>
#include <cassert>
HWSerial HWCDCSerial, Serial0; int pinLevel[64];
// ---- Duas redes simuladas: motor (7E0/7E8) na HS-CAN 500k e painel Ford (720/728) na MS-CAN 125k ----
static int fcSeen = 0;
struct twai_obj { int ctrl, bus, rate; bool listen, run; std::deque<twai_message_t> q; };
static twai_obj *ctrls[2];
struct Pending { uint32_t id; std::vector<uint8_t> d; size_t pos; int sn; bool on; } pend;   // resposta longa aguardando FC
struct InMsg { std::vector<uint8_t> d; size_t len; bool on; } inm;                            // pedido longo chegando
static twai_obj *on(int bus) { for (auto c : ctrls) if (c && c->run && c->bus == bus && c->rate == (bus == 1 ? 500 : 125)) return c; return nullptr; }
static void push(int bus, uint32_t id, std::vector<uint8_t> f) {  // quadro aparece na rede: todo controlador ligado nela recebe
  twai_message_t m = {}; m.identifier = id; m.data_length_code = 8;
  for (size_t i = 0; i < f.size() && i < 8; i++) m.data[i] = f[i];
  for (auto c : ctrls) if (c && c->run && c->bus == bus) c->q.push_back(m);
}
static void reply(int bus, uint32_t id, std::vector<uint8_t> d) {
  if (d.size() <= 7) { d.insert(d.begin(), d.size()); push(bus, id, d); return; }
  pend = { id, d, 6, 1, true };
  push(bus, id, { (uint8_t)(0x10 | d.size() >> 8), (uint8_t)d.size(), d[0], d[1], d[2], d[3], d[4], d[5] });
}
static void ecu(int bus, uint32_t rid, const std::vector<uint8_t> &q) {
  if (rid == 0x7E8) {
    if (q == std::vector<uint8_t>{0x01, 0x00}) reply(bus, rid, {0x41, 0x00, 0xBE, 0x3E, 0x80, 0x11});
    else if (q == std::vector<uint8_t>{0x01, 0x0C}) reply(bus, rid, {0x41, 0x0C, 0x0D, 0xC0});
    else if (q == std::vector<uint8_t>{0x09, 0x02}) { std::vector<uint8_t> v = {0x49, 0x02, 0x01}; for (char c : std::string("9BFZF55P0C8123456")) v.push_back(c); reply(bus, rid, v); }
    else if (q[0] == 0x22) reply(bus, rid, {0x7F, 0x22, 0x31});
  }
  if (rid == 0x728 && q.size() >= 3 && q[0] == 0x22) reply(bus, rid, {0x62, 0xDE, 0x00, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
  if (rid == 0x728 && q[0] == 0x2E) reply(bus, rid, {0x6E, q[1], q[2]});
}
esp_err_t twai_driver_install_v2(const twai_general_config_t *g, const twai_timing_config_t *t, const twai_filter_config_t *, twai_handle_t *h) {
  assert(g->controller_id == 0 || g->controller_id == 1);
  assert(!ctrls[g->controller_id]);                         // controlador livre
  int bus = g->tx_io == 4 ? 1 : 2;
  for (auto c : ctrls) assert(!c || c->bus != bus);         // cada rede num controlador só
  ctrls[g->controller_id] = *h = new twai_obj{ g->controller_id, bus, (int)t->kbps, g->mode == TWAI_MODE_LISTEN_ONLY, false, {} };
  return ESP_OK;
}
esp_err_t twai_driver_uninstall_v2(twai_handle_t h) { ctrls[h->ctrl] = nullptr; delete h; return ESP_OK; }
esp_err_t twai_start_v2(twai_handle_t h) { h->run = true; return ESP_OK; }
esp_err_t twai_stop_v2(twai_handle_t h) { h->run = false; return ESP_OK; }
esp_err_t twai_clear_receive_queue_v2(twai_handle_t h) { h->q.clear(); return ESP_OK; }
esp_err_t twai_get_status_info_v2(twai_handle_t h, twai_status_info_t *s) { *s = {}; s->state = h->run ? TWAI_STATE_RUNNING : TWAI_STATE_STOPPED; return ESP_OK; }
esp_err_t twai_initiate_recovery_v2(twai_handle_t) { return ESP_OK; }
esp_err_t twai_receive_v2(twai_handle_t h, twai_message_t *m, uint32_t ms) {
  if (h->q.empty()) { if (ms) delay(ms); return ESP_ERR_TIMEOUT; }
  *m = h->q.front(); h->q.pop_front(); return ESP_OK;
}
esp_err_t twai_transmit_v2(twai_handle_t h, const twai_message_t *m, uint32_t) {
  assert(!h->listen);                                       // rede só escutando nunca transmite
  if (!h->run) return ESP_FAIL;
  bool ok = h->rate == (h->bus == 1 ? 500 : 125) && !m->extd;
  if (!ok) return ESP_OK;  // velocidade ou formato errado: ninguém responde
  const uint8_t *d = m->data; int pci = d[0] >> 4; uint32_t id = m->identifier, bus = h->bus;
  bool toEcu = bus == 1 && (id == 0x7DF || id == 0x7E0), toIpc = bus == 2 && id == 0x720;
  if (!toEcu && !toIpc) return ESP_OK;
  uint32_t rid = toEcu ? 0x7E8 : 0x728;
  if (pci == 3 && pend.on) {  // FC do adaptador: manda o resto
    fcSeen++;
    while (pend.pos < pend.d.size()) {
      std::vector<uint8_t> f = {(uint8_t)(0x20 | (pend.sn++ & 0xF))};
      for (int i = 0; i < 7 && pend.pos < pend.d.size(); i++) f.push_back(pend.d[pend.pos++]);
      while (f.size() < 8) f.push_back(0xAA);
      push(bus, pend.id, f);
    }
    pend.on = false;
  } else if (pci == 0) ecu(bus, rid, std::vector<uint8_t>(d + 1, d + 1 + d[0]));
  else if (pci == 1) { inm = { std::vector<uint8_t>(d + 2, d + 8), (size_t)((d[0] & 0xF) << 8 | d[1]), true }; push(bus, rid, {0x30, 0, 0}); }
  else if (pci == 2 && inm.on) { for (int i = 1; i < 8 && inm.d.size() < inm.len; i++) inm.d.push_back(d[i]); if (inm.d.size() >= inm.len) { inm.on = false; ecu(bus, rid, inm.d); } }
  return ESP_OK;
}
// ---- Driver do teste ----
static std::string send(const char *c, HWSerial &port = HWCDCSerial) {
  for (const char *p = c; *p; p++) port.in.push_back(*p);
  port.in.push_back('\r');
  port.outBuf.clear();
  for (uint32_t t0 = millis(); millis() - t0 < 3000 && port.outBuf.find('>') == std::string::npos;) loop();
  std::string r = port.outBuf; for (auto &ch : r) if (ch == '\r') ch = '|';
  printf("%-22s -> %s\n", c, r.c_str());
  return r;
}
#define HAS(r, s) assert((r).find(s) != std::string::npos)
int main() {
  setvbuf(stdout, nullptr, _IONBF, 0); setup();
  HAS(send("ATZ"), "ELM327 v1.5");
  for (auto c : {"ATE0", "ATL0", "ATS0", "ATH0", "ATAT1", "ATSP0"}) HAS(send(c), "OK");
  auto r = send("0100"); HAS(r, "SEARCHING"); HAS(r, "4100BE3E8011");
  HAS(send("ATDPN"), "A6"); HAS(send("ATDP"), "AUTO, ISO 15765-4 (CAN 11/500)");
  HAS(send("010C"), "410C0DC0");
  HAS(send(""), "410C0DC0");                         // linha vazia repete
  HAS(send("0114"), "NO DATA");
  r = send("0902"); HAS(r, "014|0:490201394246|1:5A463535503043|2:38313233343536"); assert(fcSeen == 1);
  HAS(send("22F40C"), "7F2231");
  HAS(send("ATH1"), "OK"); HAS(send("010C"), "7E8 "[0] == '7' ? "7E8"  : "");
  HAS(send("ATS1"), "OK"); HAS(send("010C"), "7E8 04 41 0C 0D C0");
  HAS(send("ATH0"), "OK"); HAS(send("ATS0"), "OK");
  HAS(send("ATRV"), "V"); HAS(send("ATCV1260"), "OK"); HAS(send("ATRV"), "12.6V");
  // Ford MS-CAN: painel (720) com resposta longa e escrita longa (pedido em vários quadros)
  HAS(send("ATSPB"), "OK"); HAS(send("ATSH720"), "OK");
  r = send("22DE00"); HAS(r, "00D|0:62DE00010203|1:0405060708090A");
  HAS(send("2EDE000102030405060708090A"), "6EDE00");
  HAS(send("ATDP"), "MS-CAN FORD");
  // volta para HS-CAN com cabeçalho físico e resposta única rápida
  HAS(send("ATSP6"), "OK"); HAS(send("ATSH7E0"), "OK");
  uint32_t t0 = millis(); HAS(send("010C"), "410C0DC0"); printf("tempo físico: %u ms\n", millis() - t0); assert(millis() - t0 < 100);
  HAS(send("ATSH7DF"), "OK");
  t0 = millis(); HAS(send("010C1"), "410C0DC0"); printf("tempo com contagem: %u ms\n", millis() - t0); assert(millis() - t0 < 100);
  // LED de transmissão: acende no envio e apaga durante a espera (pisca a cada pedido)
  HAS(send("0114"), "NO DATA"); assert(pinLevel[LED_TX] == LOW);
  HAS(send("XYZ"), "?"); HAS(send("ATFOO"), "?");
  // Duas redes ao mesmo tempo: depois de conectar, a MS-CAN fica escutando e a HS-CAN em modo normal
  HAS(send("ATSP0"), "OK"); HAS(send("0100"), "4100BE3E8011");
  assert(on(1) && !on(1)->listen && on(2) && on(2)->listen);
  r = send("ATCS"); HAS(r, "HS T:00 R:00"); HAS(r, "MS(escuta)");
  // ATMAB mostra o tráfego das duas redes, cada uma com seu prefixo
  push(1, 0x201, {0x0D, 0xC0, 0, 0, 0, 0, 0, 0}); push(2, 0x420, {0x5A, 0, 0, 0, 0, 0, 0, 0});
  HWCDCSerial.late = "X"; HWCDCSerial.lateAt = millis() + 150;
  r = send("ATMAB"); HAS(r, "HS 0DC0"); HAS(r, "MS 5A00"); HAS(r, "STOPPED");
  // pedido na MS-CAN: inverte os papéis (MS normal, HS escutando) sem perder a rede do motor
  HAS(send("ATSPB"), "OK"); HAS(send("ATSH720"), "OK"); HAS(send("22DE00"), "62DE00");
  assert(on(2) && !on(2)->listen && on(1) && on(1)->listen);
  // USB nativo e UART (CH343) são canais independentes: cada um recebe só a resposta do próprio comando
  HWCDCSerial.outBuf.clear(); HAS(send("ATI", Serial0), "ELM327"); assert(HWCDCSerial.outBuf.empty());
  HAS(send("ATI", Serial0), "ELM327");
  // ATSPY1: o que chega por outro canal aparece também no USB
  HAS(send("ATSPY1"), "OK"); HWCDCSerial.outBuf.clear(); HAS(send("ATI", Serial0), "ELM327");
  HAS(HWCDCSerial.outBuf, "UART< ATI"); HAS(HWCDCSerial.outBuf, "ELM327");
  HAS(send("ATSPY0"), "OK"); HWCDCSerial.outBuf.clear(); send("ATI", Serial0); assert(HWCDCSerial.outBuf.empty());
  puts("OK firmware");
}
