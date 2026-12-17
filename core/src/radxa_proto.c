#include "nexa/radxa_proto.h"
#include "nexa/iot_rules.h"
#include <stdio.h>
#include <string.h>

size_t nexa_radxa_build_hello_req(uint32_t seq_id, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"hello\","
        "\"params\":{\"device\":\"nexa-ui\",\"versions\":[1]}}\n",
        (unsigned)seq_id);
    if (n < 0) return 0;
    return ((size_t)n >= len) ? (len - 1U) : (size_t)n;
}

size_t nexa_radxa_build_status_req(uint32_t seq_id, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(out, len,
                     "{\"version\":1,\"id\":\"%03u\",\"type\":\"request\",\"method\":\"system.status\",\"params\":{}}\n",
                     (unsigned)(seq_id % 1000U));
    if (n < 0) return 0;
    return ((size_t)n >= len) ? (len - 1U) : (size_t)n;
}

static size_t clamped_len(int n, size_t cap) {
    if (n < 0) return 0;
    return ((size_t)n >= cap) ? (cap - 1U) : (size_t)n;
}

size_t nexa_radxa_build_power_req(uint32_t seq_id, const char *action, char *out, size_t len) {
    if (!out || len == 0 || !action || action[0] == '\0') return 0;
    char esc[32];
    nexa_json_escape(action, esc, sizeof(esc));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"system.power.request\","
        "\"params\":{\"action\":\"%s\"}}\n",
        (unsigned)seq_id, esc);
    return clamped_len(n, len);
}

size_t nexa_base64_encode(const uint8_t *in, size_t in_len, char *out, size_t out_cap) {
    static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!out || out_cap == 0) return 0;
    if (!in || in_len == 0) {
        out[0] = '\0';
        return 0;
    }
    size_t j = 0;
    for (size_t i = 0; i < in_len && j + 5 <= out_cap; i += 3) {
        uint32_t a = in[i];
        uint32_t b = (i + 1 < in_len) ? in[i + 1] : 0U;
        uint32_t c = (i + 2 < in_len) ? in[i + 2] : 0U;
        uint32_t triple = (a << 16) | (b << 8) | c;
        out[j++] = B64[(triple >> 18) & 0x3FU];
        out[j++] = B64[(triple >> 12) & 0x3FU];
        out[j++] = (i + 1 < in_len) ? B64[(triple >> 6) & 0x3FU] : '=';
        out[j++] = (i + 2 < in_len) ? B64[triple & 0x3FU] : '=';
    }
    out[j] = '\0';
    return j;
}

size_t nexa_radxa_build_ai_req_ex(uint32_t seq_id, const char *prompt, bool new_chat,
                                  bool agent_mode, char *out, size_t len) {
    if (!out || len == 0 || !prompt || prompt[0] == '\0') return 0;
    char esc[384];
    nexa_json_escape(prompt, esc, sizeof(esc));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"ai.ask\","
        "\"params\":{\"prompt\":\"%s\",\"new\":%s,\"mode\":\"%s\"}}\n",
        (unsigned)seq_id, esc, new_chat ? "true" : "false", agent_mode ? "rw" : "ro");
    return clamped_len(n, len);
}

size_t nexa_radxa_build_ai_req(uint32_t seq_id, const char *prompt, bool new_chat, char *out, size_t len) {
    return nexa_radxa_build_ai_req_ex(seq_id, prompt, new_chat, false, out, len);
}

size_t nexa_radxa_build_ai_cancel_req(uint32_t seq_id, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"ai.cancel\",\"params\":{}}\n",
        (unsigned)seq_id);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_ai_voice_begin_req(uint32_t seq_id, uint32_t sample_rate, uint32_t total_bytes,
                                           const char *lang, bool agent_mode, char *out, size_t len) {
    if (!out || len == 0) return 0;
    char esc_l[16];
    nexa_json_escape((lang && lang[0]) ? lang : "vi", esc_l, sizeof(esc_l));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"ai.voice.begin\","
        "\"params\":{\"rate\":%u,\"bytes\":%u,\"lang\":\"%s\",\"mode\":\"%s\"}}\n",
        (unsigned)seq_id, (unsigned)sample_rate, (unsigned)total_bytes,
        esc_l, agent_mode ? "rw" : "ro");
    return clamped_len(n, len);
}

size_t nexa_radxa_build_ai_voice_chunk_req(uint32_t seq_id, uint32_t chunk_seq, const char *b64_data,
                                           char *out, size_t len) {
    if (!out || len == 0 || !b64_data) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"ai.voice.chunk\","
        "\"params\":{\"seq\":%u,\"data\":\"%s\"}}\n",
        (unsigned)seq_id, (unsigned)chunk_seq, b64_data);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_ai_voice_end_req(uint32_t seq_id, uint32_t total_chunks, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"ai.voice.end\","
        "\"params\":{\"chunks\":%u}}\n",
        (unsigned)seq_id, (unsigned)total_chunks);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_term_req(uint32_t seq_id, const char *cmd, char *out, size_t len) {
    if (!out || len == 0 || !cmd || cmd[0] == '\0') return 0;
    char esc[256];
    nexa_json_escape(cmd, esc, sizeof(esc));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"term.exec\","
        "\"params\":{\"cmd\":\"%s\"}}\n",
        (unsigned)seq_id, esc);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_term_input_req(uint32_t seq_id, const char *data, char *out, size_t len) {
    if (!out || len == 0 || !data || data[0] == '\0') return 0;
    char esc[256];
    nexa_json_escape(data, esc, sizeof(esc));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"term.input\","
        "\"params\":{\"data\":\"%s\"}}\n",
        (unsigned)seq_id, esc);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_term_interrupt_req(uint32_t seq_id, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"term.interrupt\",\"params\":{}}\n",
        (unsigned)seq_id);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_term_clear_req(uint32_t seq_id, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"term.clear\",\"params\":{}}\n",
        (unsigned)seq_id);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_term_sync_req(uint32_t seq_id, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"term.sync\",\"params\":{}}\n",
        (unsigned)seq_id);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_net_wifi_scan_req(uint32_t seq_id, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"net.wifi.scan\",\"params\":{}}\n",
        (unsigned)seq_id);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_net_wifi_connect_req(uint32_t seq_id, const char *ssid, const char *password,
                                             char *out, size_t len) {
    if (!out || len == 0 || !ssid || ssid[0] == '\0') return 0;
    char esc_s[96], esc_p[128];
    nexa_json_escape(ssid, esc_s, sizeof(esc_s));
    nexa_json_escape(password ? password : "", esc_p, sizeof(esc_p));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"net.wifi.connect\","
        "\"params\":{\"ssid\":\"%s\",\"password\":\"%s\"}}\n",
        (unsigned)seq_id, esc_s, esc_p);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_net_wifi_disconnect_req(uint32_t seq_id, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"net.wifi.disconnect\",\"params\":{}}\n",
        (unsigned)seq_id);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_net_wifi_power_req(uint32_t seq_id, bool on, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"net.wifi.power\","
        "\"params\":{\"on\":%s}}\n",
        (unsigned)seq_id, on ? "true" : "false");
    return clamped_len(n, len);
}

size_t nexa_radxa_build_net_bt_status_req(uint32_t seq_id, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"net.bt.status\",\"params\":{}}\n",
        (unsigned)seq_id);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_net_bt_scan_req(uint32_t seq_id, char *out, size_t len) {
    if (!out || len == 0) return 0;
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"net.bt.scan\",\"params\":{}}\n",
        (unsigned)seq_id);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_net_bt_action_req(uint32_t seq_id, const char *action, const char *mac,
                                          char *out, size_t len) {
    if (!out || len == 0 || !action || action[0] == '\0') return 0;
    char esc_a[32], esc_m[32];
    nexa_json_escape(action, esc_a, sizeof(esc_a));
    nexa_json_escape(mac ? mac : "", esc_m, sizeof(esc_m));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"net.bt.action\","
        "\"params\":{\"action\":\"%s\",\"mac\":\"%s\"}}\n",
        (unsigned)seq_id, esc_a, esc_m);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_tasks_req(uint32_t seq_id, const char *view, char *out, size_t len) {
    if (!out || len == 0) return 0;
    char esc[32];
    nexa_json_escape((view && view[0]) ? view : "overview", esc, sizeof(esc));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"tasks.info\","
        "\"params\":{\"view\":\"%s\"}}\n",
        (unsigned)seq_id, esc);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_tasks_action_req(uint32_t seq_id, const char *action, const char *target, char *out, size_t len) {
    if (!out || len == 0 || !action || action[0] == '\0') return 0;
    char esc_act[32], esc_tgt[128];
    nexa_json_escape(action, esc_act, sizeof(esc_act));
    nexa_json_escape(target ? target : "", esc_tgt, sizeof(esc_tgt));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"tasks.action\","
        "\"params\":{\"action\":\"%s\",\"target\":\"%s\"}}\n",
        (unsigned)seq_id, esc_act, esc_tgt);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_files_list_req(uint32_t seq_id, const char *path, char *out, size_t len) {
    if (!out || len == 0) return 0;
    char esc[256];
    nexa_json_escape((path && path[0]) ? path : "/home/radxa", esc, sizeof(esc));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"files.list\","
        "\"params\":{\"path\":\"%s\"}}\n",
        (unsigned)seq_id, esc);
    return clamped_len(n, len);
}

size_t nexa_radxa_build_files_read_req(uint32_t seq_id, const char *path, char *out, size_t len) {
    if (!out || len == 0 || !path || path[0] == '\0') return 0;
    char esc[256];
    nexa_json_escape(path, esc, sizeof(esc));
    int n = snprintf(
        out, len,
        "{\"version\":1,\"id\":\"%u\",\"type\":\"request\",\"method\":\"files.read\","
        "\"params\":{\"path\":\"%s\"}}\n",
        (unsigned)seq_id, esc);
    return clamped_len(n, len);
}

static bool has_valid_envelope(const char *line, char *out_type, size_t type_len) {
    if (!line || line[0] == '\0') return false;
    double ver = 0.0;
    if (!nexa_json_find_number(line, "version", &ver) || (int)ver != 1) {
        return false;
    }
    char kind[24] = {0};
    if (!nexa_json_find_string(line, "type", kind, sizeof(kind))) {
        return false;
    }
    if (out_type && type_len > 0) {
        snprintf(out_type, type_len, "%s", kind);
    }
    return (strcmp(kind, "response") == 0 || strcmp(kind, "event") == 0);
}

bool nexa_radxa_parse_message(const char *line, uint64_t now_ms,
                              nexa_radxa_telemetry_t *state, nexa_radxa_full_t *full) {
    char kind[24] = {0};
    if (!state || !has_valid_envelope(line, kind, sizeof(kind))) return false;

    char err_str[48] = {0};
    if (nexa_json_find_string(line, "error", err_str, sizeof(err_str)) && err_str[0] != '\0') {
        if (strcmp(err_str, "hello_required") == 0) {
            state->link_ready = false;
            state->connected = false;
            state->full_caps = false;
        }
        snprintf(state->status_msg, sizeof(state->status_msg), "Radxa err: %.48s", err_str);
        return true;
    }

    double selected = 0.0;
    if (nexa_json_find_number(line, "selected", &selected) && (int)selected == 1) {
        state->link_ready = true;
        state->full_caps = (strstr(line, "\"ai.ask\"") != NULL ||
                            strstr(line, "\"term.exec\"") != NULL ||
                            strstr(line, "\"ai\"") != NULL);
        state->last_rx_ms = now_ms;
        snprintf(state->status_msg, sizeof(state->status_msg),
                 state->full_caps ? "Handshake Full v1 OK" : "Handshake v1 OK");
        return true;
    }

    char approval[32] = {0};
    if (nexa_json_find_string(line, "approval", approval, sizeof(approval)) && approval[0] != '\0') {
        state->last_rx_ms = now_ms;
        snprintf(state->status_msg, sizeof(state->status_msg), "Approve on Radxa terminal");
        return true;
    }

    char ev_name[32] = {0};
    if (strcmp(kind, "event") == 0) {
        (void)nexa_json_find_string(line, "event", ev_name, sizeof(ev_name));
    }

    /* Full Mode async AI progress event (STT / streaming Codex status) */
    if (strcmp(ev_name, "ai.progress") == 0) {
        state->last_rx_ms = now_ms;
        state->ai_busy = true;
        if (full) {
            full->ai_busy = true;
            full->ai_seq++;
            if (!nexa_json_find_string(line, "stage", full->ai_stage, sizeof(full->ai_stage))) {
                snprintf(full->ai_stage, sizeof(full->ai_stage), "Thinking...");
            }
            char pr[192] = {0};
            if (nexa_json_find_string(line, "prompt", pr, sizeof(pr)) && pr[0] != '\0') {
                snprintf(full->ai_prompt, sizeof(full->ai_prompt), "%.191s", pr);
            }
        }
        return true;
    }

    /* Full Mode async AI reply event or direct response */
    if (strcmp(ev_name, "ai.reply") == 0 || strstr(line, "\"ai_text\"") != NULL) {
        state->last_rx_ms = now_ms;
        state->ai_busy = false;
        if (full) {
            full->ai_busy = false;
            full->ai_ready = true;
            full->ai_stage[0] = '\0';
            full->ai_seq++;
            if (!nexa_json_find_string_ml(line, "ai_text", full->ai_reply, sizeof(full->ai_reply))) {
                (void)nexa_json_find_string_ml(line, "text", full->ai_reply, sizeof(full->ai_reply));
            }
            if (!nexa_json_find_string(line, "ai_err", full->ai_error, sizeof(full->ai_error))) {
                full->ai_error[0] = '\0';
            }
            char pr[192] = {0};
            if (nexa_json_find_string(line, "prompt", pr, sizeof(pr)) && pr[0] != '\0') {
                snprintf(full->ai_prompt, sizeof(full->ai_prompt), "%.191s", pr);
            }
        }
        return true;
    }

    /* Full Mode terminal output event or direct response */
    if (strcmp(ev_name, "term.out") == 0 || strstr(line, "\"term_out\"") != NULL) {
        state->last_rx_ms = now_ms;
        bool busy = false;
        (void)nexa_json_find_bool(line, "busy", &busy);
        state->term_busy = busy;
        char cwd_buf[128] = {0};
        if (nexa_json_find_string(line, "cwd", cwd_buf, sizeof(cwd_buf)) && cwd_buf[0] != '\0') {
            snprintf(state->cwd, sizeof(state->cwd), "%.95s", cwd_buf);
        }
        if (full) {
            full->term_busy = busy;
            full->term_seq++;
            double rc = 0.0;
            if (nexa_json_find_number(line, "rc", &rc)) {
                full->term_rc = (int)rc;
            }
            if (cwd_buf[0] != '\0') {
                snprintf(full->term_cwd, sizeof(full->term_cwd), "%s", cwd_buf);
            }
            if (!nexa_json_find_string_ml(line, "term_out", full->term_out, sizeof(full->term_out))) {
                (void)nexa_json_find_string_ml(line, "out", full->term_out, sizeof(full->term_out));
            }
            char cmd_buf[128] = {0};
            if (nexa_json_find_string(line, "cmd", cmd_buf, sizeof(cmd_buf))) {
                snprintf(full->term_last_cmd, sizeof(full->term_last_cmd), "%s", cmd_buf);
            }
        }
        return true;
    }

    /* Full Mode Tasks / Services / Projects response */
    if (strstr(line, "\"tasks_view\"") != NULL) {
        state->last_rx_ms = now_ms;
        if (full) {
            full->tasks_seq++;
            (void)nexa_json_find_string(line, "tasks_view", full->tasks_view, sizeof(full->tasks_view));
            (void)nexa_json_find_string_ml(line, "text", full->tasks_text, sizeof(full->tasks_text));
            if (!nexa_json_find_string_ml(line, "items", full->tasks_items, sizeof(full->tasks_items))) {
                full->tasks_items[0] = '\0';
            }
        }
        return true;
    }

    /* Full Mode File Browser directory list */
    if (strstr(line, "\"entries\"") != NULL) {
        state->last_rx_ms = now_ms;
        if (full) {
            full->files_seq++;
            (void)nexa_json_find_string(line, "path", full->files_path, sizeof(full->files_path));
            (void)nexa_json_find_string(line, "parent", full->files_parent, sizeof(full->files_parent));
            (void)nexa_json_find_string_ml(line, "entries", full->files_entries, sizeof(full->files_entries));
        }
        return true;
    }

    /* Full Mode File Read preview */
    if (strstr(line, "\"file_text\"") != NULL) {
        state->last_rx_ms = now_ms;
        if (full) {
            full->preview_seq++;
            (void)nexa_json_find_string(line, "path", full->preview_path, sizeof(full->preview_path));
            (void)nexa_json_find_string_ml(line, "file_text", full->preview_text, sizeof(full->preview_text));
        }
        return true;
    }

    /* Full Mode Radxa Wi-Fi Manager event/response */
    if (strcmp(ev_name, "net.wifi") == 0 ||
        strstr(line, "\"rwifi_items\"") != NULL ||
        strstr(line, "\"wifi_radio\"") != NULL) {
        state->last_rx_ms = now_ms;
        if (full) {
            full->rwifi_seq++;
            bool bval = false;
            if (nexa_json_find_bool(line, "wifi_radio", &bval)) full->rwifi_radio = bval;
            if (nexa_json_find_bool(line, "wifi_busy", &bval)) full->rwifi_busy = bval;
            else full->rwifi_busy = false;
            if (!nexa_json_find_string(line, "connected_ssid", full->rwifi_ssid, sizeof(full->rwifi_ssid))) {
                full->rwifi_ssid[0] = '\0';
            }
            if (!nexa_json_find_string(line, "wifi_ip", full->rwifi_ip, sizeof(full->rwifi_ip))) {
                full->rwifi_ip[0] = '\0';
            }
            (void)nexa_json_find_string(line, "wifi_status", full->rwifi_status, sizeof(full->rwifi_status));
            (void)nexa_json_find_string_ml(line, "rwifi_items", full->rwifi_items, sizeof(full->rwifi_items));
        }
        return true;
    }

    /* Full Mode Radxa Bluetooth Manager event/response */
    if (strcmp(ev_name, "net.bt") == 0 ||
        strstr(line, "\"rbt_items\"") != NULL ||
        strstr(line, "\"bt_powered\"") != NULL) {
        state->last_rx_ms = now_ms;
        if (full) {
            full->rbt_seq++;
            bool bval = false;
            if (nexa_json_find_bool(line, "bt_powered", &bval)) full->rbt_powered = bval;
            if (nexa_json_find_bool(line, "bt_scanning", &bval)) full->rbt_scanning = bval;
            else full->rbt_scanning = false;
            if (!nexa_json_find_string(line, "bt_name", full->rbt_name, sizeof(full->rbt_name))) {
                full->rbt_name[0] = '\0';
            }
            (void)nexa_json_find_string(line, "bt_status", full->rbt_status, sizeof(full->rbt_status));
            (void)nexa_json_find_string_ml(line, "rbt_items", full->rbt_items, sizeof(full->rbt_items));
        }
        return true;
    }

    /* AI/Term immediate accepted ack */
    bool accepted = false;
    if (nexa_json_find_bool(line, "wifi_accepted", &accepted) && accepted) {
        state->last_rx_ms = now_ms;
        if (full) {
            full->rwifi_busy = true;
            full->rwifi_seq++;
            (void)nexa_json_find_string(line, "wifi_status", full->rwifi_status, sizeof(full->rwifi_status));
        }
        return true;
    }
    if (nexa_json_find_bool(line, "bt_accepted", &accepted) && accepted) {
        state->last_rx_ms = now_ms;
        if (full) {
            full->rbt_scanning = true;
            full->rbt_seq++;
            (void)nexa_json_find_string(line, "bt_status", full->rbt_status, sizeof(full->rbt_status));
        }
        return true;
    }
    if (nexa_json_find_bool(line, "ai_accepted", &accepted) && accepted) {
        state->last_rx_ms = now_ms;
        state->ai_busy = true;
        if (full) {
            full->ai_busy = true;
            full->ai_error[0] = '\0';
            if (!nexa_json_find_string(line, "stage", full->ai_stage, sizeof(full->ai_stage))) {
                snprintf(full->ai_stage, sizeof(full->ai_stage), "Queued...");
            }
        }
        return true;
    }
    if (nexa_json_find_bool(line, "ai_cancelled", &accepted)) {
        state->last_rx_ms = now_ms;
        state->ai_busy = false;
        if (full) {
            full->ai_busy = false;
            full->ai_seq++;
            snprintf(full->ai_stage, sizeof(full->ai_stage), "Cancelled");
        }
        return true;
    }
    if (nexa_json_find_bool(line, "term_accepted", &accepted) && accepted) {
        state->last_rx_ms = now_ms;
        state->term_busy = true;
        if (full) full->term_busy = true;
        return true;
    }

    double cpu = 0.0;
    if (nexa_json_find_number(line, "cpu", &cpu) ||
        nexa_json_find_number(line, "cpu_usage", &cpu)) {
        double ram = 0.0, disk = 0.0, temp = 0.0, up = 0.0;
        (void)(nexa_json_find_number(line, "ram", &ram) ||
               nexa_json_find_number(line, "ram_usage", &ram));
        (void)(nexa_json_find_number(line, "disk", &disk) ||
               nexa_json_find_number(line, "storage_usage", &disk));
        bool has_t = (nexa_json_find_number(line, "temp", &temp) ||
                      nexa_json_find_number(line, "temperature", &temp));

        char net[24] = {0};
        if (!nexa_json_find_string(line, "network", net, sizeof(net)) || net[0] == '\0') {
            snprintf(net, sizeof(net), "unknown");
        }

        char ip[24] = {0};
        if (nexa_json_find_string(line, "ip", ip, sizeof(ip))) {
            snprintf(state->ip_addr, sizeof(state->ip_addr), "%s", ip);
        }
        if (nexa_json_find_number(line, "uptime_s", &up) && up >= 0.0) {
            state->uptime_s = (uint32_t)up;
        }
        bool b_val = false;
        if (nexa_json_find_bool(line, "ai_busy", &b_val)) {
            state->ai_busy = b_val;
            if (full) full->ai_busy = b_val;
        }
        if (nexa_json_find_bool(line, "term_busy", &b_val)) {
            state->term_busy = b_val;
            if (full) full->term_busy = b_val;
        }
        char cwd_buf[96] = {0};
        if (nexa_json_find_string(line, "cwd", cwd_buf, sizeof(cwd_buf)) && cwd_buf[0] != '\0') {
            snprintf(state->cwd, sizeof(state->cwd), "%s", cwd_buf);
            if (full) snprintf(full->term_cwd, sizeof(full->term_cwd), "%s", cwd_buf);
        }

        state->cpu_pct = (float)cpu;
        state->ram_pct = (float)ram;
        state->disk_pct = (float)disk;
        state->has_temp = has_t;
        state->temp_c = has_t ? (float)temp : 0.0f;
        snprintf(state->network, sizeof(state->network), "%s", net);
        state->connected = true;
        state->link_ready = true;
        state->rx_packets++;
        state->last_rx_ms = now_ms;
        snprintf(state->status_msg, sizeof(state->status_msg), "Connected (%.20s)", state->network);
        return true;
    }

    return true;
}

bool nexa_radxa_parse_response(const char *line, uint64_t now_ms, nexa_radxa_telemetry_t *state) {
    return nexa_radxa_parse_message(line, now_ms, state, NULL);
}

void nexa_radxa_check_timeout(nexa_radxa_telemetry_t *state, uint64_t now_ms, uint32_t timeout_ms) {
    if (!state) return;
    if ((state->connected || state->link_ready) &&
        now_ms >= state->last_rx_ms &&
        (now_ms - state->last_rx_ms) > (uint64_t)timeout_ms) {
        state->connected = false;
        state->link_ready = false;
        state->full_caps = false;
        state->has_temp = false;
        state->ai_busy = false;
        state->term_busy = false;
        state->cpu_pct = 0.0f;
        state->ram_pct = 0.0f;
        state->temp_c = 0.0f;
        state->disk_pct = 0.0f;
        state->uptime_s = 0;
        state->network[0] = '\0';
        state->ip_addr[0] = '\0';
        snprintf(state->status_msg, sizeof(state->status_msg), "Radxa disconnected");
    }
}

bool nexa_radxa_parse_hello_or_status(const char *line, char *out_summary, size_t len) {
    if (!has_valid_envelope(line, NULL, 0)) return false;
    if (out_summary && len > 0) {
        if (strstr(line, "cpu_usage") != NULL || strstr(line, "\"cpu\"") != NULL) {
            snprintf(out_summary, len, "Radxa system.status OK");
        } else {
            snprintf(out_summary, len, "Radxa Protocol v1 response OK");
        }
    }
    return true;
}
