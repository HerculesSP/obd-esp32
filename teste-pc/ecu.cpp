// Ponta a ponta no PC: o firmware do adaptador conversando com o simulador-ecu por uma rede CAN de mentira.
// cd teste-pc && g++ -std=gnu++2a -I. -o /tmp/ecu ecu.cpp -lpthread && /tmp/ecu
#include "../obd-esp32.ino"
#include <atomic>
#include <cassert>
#include <mutex>
#include <thread>
#include <vector>
HWSerial HWCDCSerial, Serial0, ecuSer; int pinLevel[64];
static thread_local bool inEcu = false;
#define HWCDCSerial ecuSer
namespace ecu {
#include "../simulador-ecu/simulador-ecu.ino"
}
#undef HWCDCSerial

// ---- Rede: cada quadro chega em todo controlador ligado na mesma rede e na mesma velocidade ----
struct twai_obj { int bus, rate; bool listen, run; std::deque<twai_message_t> q; };
static std::mutex mu;
static std::vector<twai_obj *> nodes;
esp_err_t twai_driver_install_v2(const twai_general_config_t *g, const twai_timing_config_t *t, const twai_filter_config_t *, twai_handle_t *h) {
  std::lock_guard<std::mutex> l(mu);
  int bus = inEcu ? (ecu::ms ? 2 : 1) : (g->tx_io == HS_TX ? 1 : 2);
  nodes.push_back(*h = new twai_obj{bus, (int)t->kbps, g->mode == TWAI_MODE_LISTEN_ONLY, false, {}});
  return ESP_OK;
}
esp_err_t twai_driver_uninstall_v2(twai_handle_t h) {
  std::lock_guard<std::mutex> l(mu);
  nodes.erase(std::find(nodes.begin(), nodes.end(), h)); delete h; return ESP_OK;
}
esp_err_t twai_start_v2(twai_handle_t h) { std::lock_guard<std::mutex> l(mu); h->run = true; return ESP_OK; }
esp_err_t twai_stop_v2(twai_handle_t h) { std::lock_guard<std::mutex> l(mu); h->run = false; return ESP_OK; }
esp_err_t twai_clear_receive_queue_v2(twai_handle_t h) { std::lock_guard<std::mutex> l(mu); h->q.clear(); return ESP_OK; }
esp_err_t twai_get_status_info_v2(twai_handle_t h, twai_status_info_t *s) { std::lock_guard<std::mutex> l(mu); *s = {}; s->state = h->run ? TWAI_STATE_RUNNING : TWAI_STATE_STOPPED; return ESP_OK; }
esp_err_t twai_initiate_recovery_v2(twai_handle_t) { return ESP_OK; }
esp_err_t twai_transmit_v2(twai_handle_t h, const twai_message_t *m, uint32_t) {
  std::lock_guard<std::mutex> l(mu);
  assert(!h->listen);
  if (!h->run) return ESP_FAIL;
  for (auto n : nodes) if (n != h && n->run && n->bus == h->bus && n->rate == h->rate) n->q.push_back(*m);
  return ESP_OK;
}
esp_err_t twai_receive_v2(twai_handle_t h, twai_message_t *m, uint32_t ms) {
  for (uint32_t t0 = millis();; delay(1)) {
    { std::lock_guard<std::mutex> l(mu); if (!h->q.empty()) { *m = h->q.front(); h->q.pop_front(); return ESP_OK; } }
    if (millis() - t0 >= ms) return ESP_ERR_TIMEOUT;
  }
}

static std::string send(const char *c) {
  for (const char *p = c; *p; p++) HWCDCSerial.in.push_back(*p);
  HWCDCSerial.in.push_back('\r');
  HWCDCSerial.outBuf.clear();
  for (uint32_t t0 = millis(); millis() - t0 < 3000 && HWCDCSerial.outBuf.find('>') == std::string::npos;) loop();
  std::string r = HWCDCSerial.outBuf; for (auto &ch : r) if (ch == '\r') ch = '|';
  printf("%-30s -> %s\n", c, r.c_str());
  return r;
}
#define HAS(r, s) assert((r).find(s) != std::string::npos)
static std::atomic<char> ecuCmd{0};
static std::atomic<bool> quit{false};

int main() {
  setvbuf(stdout, nullptr, _IONBF, 0);
  std::thread t([] { inEcu = true; ecu::setup(); while (!quit) { if (char c = ecuCmd.exchange(0)) ecuSer.in.push_back(c); ecu::loop(); } });
  delay(50); setup();
  HAS(send("ATZ"), "ELM327");
  for (auto c : {"ATE0", "ATL0", "ATS0", "ATH0", "ATSP0"}) HAS(send(c), "OK");
  HAS(send("0100"), "4100181A8000");
  HAS(send("ATDPN"), "A6");
  HAS(send("010C"), "410C");
  HAS(send("0105"), "410582");
  HAS(send("0114"), "NO DATA");
  HAS(send("0902"), "0:490201394246");
  HAS(send("0900"), "490040000000");
  HAS(send("03"), "43010301"); HAS(send("04"), "44"); HAS(send("03"), "4300");
  HAS(send("ATSH7E0"), "OK"); HAS(send("22F40C"), "7F2231"); HAS(send("3E00"), "7E00");
  // painel Ford na MS-CAN: As-Built lido, gravado em vários quadros e lido de novo
  ecuCmd = 'm'; delay(100);
  HAS(send("ATSPB"), "OK"); HAS(send("ATSH720"), "OK");
  HAS(send("22DE00"), "0:62DE00010203");
  HAS(send("2EDE000A0B0C0D0E0F10111213"), "6EDE00");
  HAS(send("22DE00"), "0:62DE000A0B0C");
  HAS(send("ATH1"), "OK");
  HWCDCSerial.late = "X"; HWCDCSerial.lateAt = millis() + 300;
  HAS(send("ATMA"), "420");
  quit = true; t.join();
  puts("OK simulador");
}
