#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool connected;
    bool link_ready;
    bool full_caps;
    bool has_temp;
    bool ai_busy;
    bool term_busy;
    float cpu_pct;
    float ram_pct;
    float temp_c;
    float disk_pct;
    uint32_t uptime_s;
    char network[24];
    char ip_addr[24];
    char cwd[96];
    char status_msg[64];
    uint32_t rx_packets;
    uint64_t last_rx_ms;
} nexa_radxa_telemetry_t;

typedef struct {
    /* Codex AI */
    bool ai_busy;
    bool ai_ready;
    bool ai_agent_mode;
    uint32_t ai_seq;
    char ai_prompt[192];
    char ai_stage[64];
    char ai_reply[1536];
    char ai_error[96];
    /* Terminal */
    bool term_busy;
    int term_rc;
    uint32_t term_seq;
    char term_cwd[128];
    char term_last_cmd[128];
    char term_out[1400];
    /* Tasks & Services */
    uint32_t tasks_seq;
    char tasks_view[16];
    char tasks_text[1200];
    char tasks_items[512]; /* newline-delimited "name|meta|state" rows */
    /* Radxa Files */
    uint32_t files_seq;
    char files_path[160];
    char files_parent[160];
    char files_entries[1200]; /* newline-delimited "D|name|0" or "F|name|123" */
    uint32_t preview_seq;
    char preview_path[160];
    char preview_text[1200];
    /* Radxa Wi-Fi Manager (nmcli) */
    uint32_t rwifi_seq;
    bool rwifi_radio;
    bool rwifi_busy;
    char rwifi_ssid[48];
    char rwifi_ip[24];
    char rwifi_status[64];
    char rwifi_items[768]; /* newline-delimited "in_use|ssid|signal|sec" */
    /* Radxa Bluetooth Manager (bluetoothctl) */
    uint32_t rbt_seq;
    bool rbt_powered;
    bool rbt_scanning;
    char rbt_name[32];
    char rbt_status[64];
    char rbt_items[768]; /* newline-delimited "state|mac|name" */
} nexa_radxa_full_t;

size_t nexa_radxa_build_hello_req(uint32_t seq_id, char *out, size_t len);
size_t nexa_radxa_build_status_req(uint32_t seq_id, char *out, size_t len);
size_t nexa_radxa_build_power_req(uint32_t seq_id, const char *action, char *out, size_t len);
size_t nexa_base64_encode(const uint8_t *in, size_t in_len, char *out, size_t out_cap);
size_t nexa_radxa_build_ai_req(uint32_t seq_id, const char *prompt, bool new_chat, char *out, size_t len);
size_t nexa_radxa_build_ai_req_ex(uint32_t seq_id, const char *prompt, bool new_chat, bool agent_mode, char *out, size_t len);
size_t nexa_radxa_build_ai_cancel_req(uint32_t seq_id, char *out, size_t len);
size_t nexa_radxa_build_ai_voice_begin_req(uint32_t seq_id, uint32_t sample_rate, uint32_t total_bytes,
                                           const char *lang, bool agent_mode, char *out, size_t len);
size_t nexa_radxa_build_ai_voice_chunk_req(uint32_t seq_id, uint32_t chunk_seq, const char *b64_data,
                                           char *out, size_t len);
size_t nexa_radxa_build_ai_voice_end_req(uint32_t seq_id, uint32_t total_chunks, char *out, size_t len);
size_t nexa_radxa_build_term_req(uint32_t seq_id, const char *cmd, char *out, size_t len);
size_t nexa_radxa_build_term_input_req(uint32_t seq_id, const char *data, char *out, size_t len);
size_t nexa_radxa_build_term_interrupt_req(uint32_t seq_id, char *out, size_t len);
size_t nexa_radxa_build_term_clear_req(uint32_t seq_id, char *out, size_t len);
size_t nexa_radxa_build_term_sync_req(uint32_t seq_id, char *out, size_t len);
size_t nexa_radxa_build_net_wifi_scan_req(uint32_t seq_id, char *out, size_t len);
size_t nexa_radxa_build_net_wifi_connect_req(uint32_t seq_id, const char *ssid, const char *password, char *out, size_t len);
size_t nexa_radxa_build_net_wifi_disconnect_req(uint32_t seq_id, char *out, size_t len);
size_t nexa_radxa_build_net_wifi_power_req(uint32_t seq_id, bool on, char *out, size_t len);
size_t nexa_radxa_build_net_bt_status_req(uint32_t seq_id, char *out, size_t len);
size_t nexa_radxa_build_net_bt_scan_req(uint32_t seq_id, char *out, size_t len);
size_t nexa_radxa_build_net_bt_action_req(uint32_t seq_id, const char *action, const char *mac, char *out, size_t len);
size_t nexa_radxa_build_tasks_req(uint32_t seq_id, const char *view, char *out, size_t len);
size_t nexa_radxa_build_tasks_action_req(uint32_t seq_id, const char *action, const char *target, char *out, size_t len);
size_t nexa_radxa_build_files_list_req(uint32_t seq_id, const char *path, char *out, size_t len);
size_t nexa_radxa_build_files_read_req(uint32_t seq_id, const char *path, char *out, size_t len);
bool nexa_radxa_parse_message(const char *line, uint64_t now_ms, nexa_radxa_telemetry_t *state, nexa_radxa_full_t *full);
bool nexa_radxa_parse_response(const char *line, uint64_t now_ms, nexa_radxa_telemetry_t *state);
void nexa_radxa_check_timeout(nexa_radxa_telemetry_t *state, uint64_t now_ms, uint32_t timeout_ms);
bool nexa_radxa_parse_hello_or_status(const char *line, char *out_summary, size_t len);

#ifdef __cplusplus
}
#endif
