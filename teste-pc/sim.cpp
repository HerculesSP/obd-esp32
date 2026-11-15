#include "../obd-esp32.ino"
#include <vector>
#include <cassert>
HWSerial HWCDCSerial, Serial0; int pinLevel[64];
// ---- Central simulada: motor (7E0/7E8, HS-CAN 500k) e painel Ford (720/728, MS-CAN 125k) ----
static bool inst = false, run = false; static int bus = 0, rate = 0, fcSeen = 0;
static std::deque<twai_message_t> rxq;
struct Pending { uint32_t id; std::vector<uint8_t> d; size_t pos; int sn; bool on; } pend;   // resposta longa aguardando FC
struct InMsg { std::vector<uint8_t> d; size_t len; bool on; } inm;                            // pedido longo chegando
static void push(uint32_t id, std::vector<uint8_t> f) { twai_message_t m = {}; m.identifier = id; m.data_length_code = 8; for (size_t i = 0; i < f.size() && i < 8; i++) m.data[i] = f[i]; rxq.push_back(m); }
static void reply(uint32_t id, std::vector<uint8_t> d) {
  if (d.size() <= 7) { d.insert(d.begin(), d.size()); push(id, d); return; }
  pend = { id, d, 6, 1, true };
  push(id, { (uint8_t)(0x10 | d.size() >> 8), (uint8_t)d.size(), d[0], d[1], d[2], d[3], d[4], d[5] });
}
static void ecu(uint32_t rid, const std::vector<uint8_t> &q) {
  if (rid == 0x7E8) {
    if (q == std::vector<uint8_t>{0x01, 0x00}) reply(rid, {0x41, 0x00, 0xBE, 0x3E, 0x80, 0x11});
    else if (q == std::vector<uint8_t>{0x01, 0x0C}) reply(rid, {0x41, 0x0C, 0x0D, 0xC0});
    else if (q == std::vector<uint8_t>{0x09, 0x02}) { std::vector<uint8_t> v = {0x49, 0x02, 0x01}; for (char c : std::string("9BFZF55P0C8123456")) v.push_back(c); reply(rid, v); }
    else if (q[0] == 0x22) reply(rid, {0x7F, 0x22, 0x31});
  }
  if (rid == 0x728 && q.size() >= 3 && q[0] == 0x22) reply(rid, {0x62, 0xDE, 0x00, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
  if (rid == 0x728 && q[0] == 0x2E) reply(rid, {0x6E, q[1], q[2]});
}
esp_err_t twai_driver_install(const twai_general_config_t *g, const twai_timing_config_t *t, const twai_filter_config_t *) {
  assert(!inst); inst = true; bus = g->tx_io == 4 ? 1 : 2; rate = t->kbps;
  assert(pinLevel[bus == 1 ? 6 : 4] == HIGH);  // transceptor da outra rede em recessivo
  return ESP_OK;
}
esp_err_t twai_driver_uninstall() { inst = run = false; return ESP_OK; }
esp_err_t twai_start() { run = inst; return run ? ESP_OK : ESP_FAIL; }
esp_err_t twai_stop() { run = false; return ESP_OK; }
esp_err_t twai_clear_receive_queue() { rxq.clear(); return ESP_OK; }
esp_err_t twai_get_status_info(twai_status_info_t *s) { *s = {}; s->state = run ? TWAI_STATE_RUNNING : TWAI_STATE_STOPPED; return ESP_OK; }
esp_err_t twai_initiate_recovery() { return ESP_OK; }
esp_err_t twai_receive(twai_message_t *m, uint32_t ms) {
  if (rxq.empty()) { delay(ms ? ms : 1); return ESP_ERR_TIMEOUT; }
  *m = rxq.front(); rxq.pop_front(); return ESP_OK;
}
esp_err_t twai_transmit(const twai_message_t *m, uint32_t) {
  if (!run) return ESP_FAIL;
  bool hs = bus == 1 && rate == 500 && !m->extd, ms = bus == 2 && rate == 125 && !m->extd;
  if (!hs && !ms) return ESP_OK;  // rede errada: ninguém responde
  const uint8_t *d = m->data; int pci = d[0] >> 4; uint32_t id = m->identifier;
  bool toEcu = hs && (id == 0x7DF || id == 0x7E0), toIpc = ms && id == 0x720;
  if (!toEcu && !toIpc) return ESP_OK;
  uint32_t rid = toEcu ? 0x7E8 : 0x728;
  if (pci == 3 && pend.on) {  // FC do adaptador: manda o resto
    fcSeen++;
    while (pend.pos < pend.d.size()) {
      std::vector<uint8_t> f = {(uint8_t)(0x20 | (pend.sn++ & 0xF))};
      for (int i = 0; i < 7 && pend.pos < pend.d.size(); i++) f.push_back(pend.d[pend.pos++]);
      while (f.size() < 8) f.push_back(0xAA);
      push(pend.id, f);
    }
    pend.on = false;
  } else if (pci == 0) ecu(rid, std::vector<uint8_t>(d + 1, d + 1 + d[0]));
  else if (pci == 1) { inm = { std::vector<uint8_t>(d + 2, d + 8), (size_t)((d[0] & 0xF) << 8 | d[1]), true }; push(rid, {0x30, 0, 0}); }
  else if (pci == 2 && inm.on) { for (int i = 1; i < 8 && inm.d.size() < inm.len; i++) inm.d.push_back(d[i]); if (inm.d.size() >= inm.len) { inm.on = false; ecu(rid, inm.d); } }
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
  HAS(send("XYZ"), "?"); HAS(send("ATFOO"), "?");
  // USB nativo e UART (CH343) são canais independentes: cada um recebe só a resposta do próprio comando
  HWCDCSerial.outBuf.clear(); HAS(send("ATI", Serial0), "ELM327"); assert(HWCDCSerial.outBuf.empty());
  HAS(send("ATI", Serial0), "ELM327");
  puts("OK firmware");
}
