// Dublê do driver TWAI (mesmos nomes do ESP-IDF 5.x) com uma central simulada.
#pragma once
#include <cstdint>
typedef int esp_err_t; typedef int gpio_num_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_TIMEOUT 0x107
#define pdMS_TO_TICKS(x) (x)
typedef enum { TWAI_MODE_NORMAL, TWAI_MODE_NO_ACK, TWAI_MODE_LISTEN_ONLY } twai_mode_t;
typedef enum { TWAI_STATE_STOPPED, TWAI_STATE_RUNNING, TWAI_STATE_BUS_OFF, TWAI_STATE_RECOVERING } twai_state_t;
typedef struct { union { struct { uint32_t extd:1, rtr:1, ss:1, self:1, dlc_non_comp:1, reserved:27; }; uint32_t flags; }; uint32_t identifier; uint8_t data_length_code; uint8_t data[8]; } twai_message_t;
typedef struct { int controller_id; twai_mode_t mode; gpio_num_t tx_io, rx_io; int clkout_io, bus_off_io; uint32_t tx_queue_len, rx_queue_len, alerts_enabled, clkout_divider; int intr_flags; } twai_general_config_t;
typedef struct { uint32_t kbps; } twai_timing_config_t;
typedef struct { uint32_t acceptance_code, acceptance_mask; bool single_filter; } twai_filter_config_t;
typedef struct { twai_state_t state; uint32_t msgs_to_tx, msgs_to_rx, tx_error_counter, rx_error_counter, tx_failed_count, rx_missed_count, rx_overrun_count, arb_lost_count, bus_error_count; } twai_status_info_t;
#define TWAI_GENERAL_CONFIG_DEFAULT(tx, rx, m) { .controller_id = 0, .mode = m, .tx_io = tx, .rx_io = rx, .clkout_io = -1, .bus_off_io = -1, .tx_queue_len = 5, .rx_queue_len = 5, .alerts_enabled = 0, .clkout_divider = 0, .intr_flags = 0 }
#define TWAI_TIMING_CONFIG_500KBITS() { .kbps = 500 }
#define TWAI_TIMING_CONFIG_250KBITS() { .kbps = 250 }
#define TWAI_TIMING_CONFIG_125KBITS() { .kbps = 125 }
#define TWAI_FILTER_CONFIG_ACCEPT_ALL() { .acceptance_code = 0, .acceptance_mask = 0xFFFFFFFF, .single_filter = true }
typedef struct twai_obj *twai_handle_t;
esp_err_t twai_driver_install_v2(const twai_general_config_t *, const twai_timing_config_t *, const twai_filter_config_t *, twai_handle_t *);
esp_err_t twai_driver_uninstall_v2(twai_handle_t);
esp_err_t twai_start_v2(twai_handle_t);
esp_err_t twai_stop_v2(twai_handle_t);
esp_err_t twai_transmit_v2(twai_handle_t, const twai_message_t *, uint32_t);
esp_err_t twai_receive_v2(twai_handle_t, twai_message_t *, uint32_t);
esp_err_t twai_get_status_info_v2(twai_handle_t, twai_status_info_t *);
esp_err_t twai_initiate_recovery_v2(twai_handle_t);
esp_err_t twai_clear_receive_queue_v2(twai_handle_t);
