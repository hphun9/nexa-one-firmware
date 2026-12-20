#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { TALK, LEARN, CONFIG, INPUT } page_t;
typedef struct {
    page_t page;
    enum { CALM, DELIGHT, PUZZLED, REPLY } mood;
    uint64_t face_start;
    bool online, recording, pending, waiting;
    int teach, field;
    unsigned loud, noise;
    uint64_t start, last_sound, armed_until, saved_until;
    bool imported;
    bot_sample_t refs[3];
    bot_api_t cfg, edit;
    lv_obj_t *sprite, *caption, *mic, *reply_box, *text, *input, *kb;
    char answer[1024];
} bot_view_t;
static const char *const phrase[]={"Xin chào Alpha", "Mấy giờ rồi?", "Pin còn bao nhiêu?"};
static const char *const keys[]={"alpha_hi","alpha_time","alpha_cell"};
static const char *const fields[]={"URL HTTPS", "Model", "API key"};
static const char api_key[]="alpha_api1";
static void render(nexa_ui_app_t *a);
static void wipe(void *p,size_t n) { volatile unsigned char *s=p; while (n--) *s++=0; }
static bool store(const nexa_hal_t *h,const char *key,const char *text) {
    char check[640]={0};
    bool ok=h->nvs_get_str && h->nvs_set_str && h->nvs_commit &&
        h->nvs_set_str(h->ctx,key,text)==NEXA_OK && h->nvs_commit(h->ctx)==NEXA_OK &&
        h->nvs_get_str(h->ctx,key,check,sizeof(check))==NEXA_OK && !strcmp(text,check);
    wipe(check,sizeof(check));
    return ok;
}
static bool remember(const nexa_hal_t *h,int id,const bot_sample_t *sample) {
    const uint8_t *p=(const uint8_t*)sample;
    char buf[2*sizeof(*sample)+1];
    for (size_t i=0;i<sizeof(*sample);i++) snprintf(buf+i*2,3,"%02x",p[i]);
    return store(h,keys[id],buf);
}
static void load(nexa_ui_app_t *a) {
    bot_view_t *v=a->screen_ctx;
    const nexa_hal_t *h=a->hal;
    if (!h->nvs_get_str) return;
    char buf[640]={0};
    if (h->nvs_get_str(h->ctx,api_key,buf,sizeof(buf))==NEXA_OK && !bot_unpack(&v->cfg,buf))
        wipe(&v->cfg,sizeof(v->cfg));
    wipe(buf,sizeof(buf));
    const char *digits="0123456789abcdef";
    for (int i=0;i<3;i++) {
        uint8_t *p=(uint8_t*)&v->refs[i];
        if (h->nvs_get_str(h->ctx,keys[i],buf,sizeof(buf))!=NEXA_OK ||
            strlen(buf)!=2*sizeof(bot_sample_t) || strspn(buf,digits)!=strlen(buf)) continue;
        for (size_t k=0;k<sizeof(bot_sample_t);k++)
            p[k]=(uint8_t)((strchr(digits,buf[2*k])-digits)*16+(strchr(digits,buf[2*k+1])-digits));
    }
}
static bool trouble(const char *s) {
    const char *const words[]={"Tớ chưa", "Không ", "Chưa ", "Lỗi ", "HTTP ", "API không", "Cần ", "Mic bận", "Mở API"};
    for (unsigned i=0;i<sizeof(words)/sizeof(*words);i++) if (!strncmp(s,words[i],strlen(words[i]))) return true;
    return false;
}
static void answer(bot_view_t *v,const char *s) {
    v->mood=trouble(s)?PUZZLED:CALM;
    snprintf(v->answer,sizeof(v->answer),"%s",s);
    if (v->text) {
        lv_label_set_text(v->text,v->answer);
        if (v->reply_box) lv_obj_scroll_to_y(v->reply_box,0,LV_ANIM_OFF);
    }
}
static void local(nexa_ui_app_t *a,const int16_t *pcm,size_t n,uint64_t now) {
    bot_view_t *v=a->screen_ctx;
    bot_sample_t q;
    if (!bot_sample(pcm,n,&q)) { answer(v,"Tớ chưa nghe rõ. Nói một câu ngắn hơn 4 giây nhé."); return; }
    if (v->teach>=0) {
        if (!remember(a->hal,v->teach,&q)) answer(v,"Không lưu được mẫu. Kiểm tra bộ nhớ.");
        else {
            v->refs[v->teach]=q;
            answer(v,"Đã học. Chọn câu khác hoặc quay lại để thử.");
        }
        return;
    }
    char line[140];
    switch (bot_match(&q,v->refs)) {
        case 0: answer(v,"Chào cậu! Tớ là Alpha. Hôm nay cậu thế nào?"); v->mood=DELIGHT; break;
        case 1: {
            if (!a->clock.valid_time) { answer(v,"Cậu đặt giờ trong Clock trước nhé."); break; }
            uint8_t hh,mm,ss;
            nexa_clock_get_hm_s(&a->clock,now,&hh,&mm,&ss);
            snprintf(line,sizeof(line),"Bây giờ là %02u:%02u.",hh,mm);
            answer(v,line); break;
        }
        case 2:
            if (!a->last_power.vbat_valid) { answer(v,"Tớ chưa đọc được pin."); break; }
            snprintf(line,sizeof(line),"Pin còn khoảng %u%% (%ld mV).",a->last_power.est_pct,(long)a->last_power.vbat_mv);
            answer(v,line); break;
        default: answer(v,"Tớ chưa nhận ra câu này. Thử lại hoặc chọn Học mẫu.");
    }
    if (v->mood==CALM) v->mood=REPLY;
}
static void clear_clip(nexa_ui_app_t *a) {
    bot_view_t *v=a->screen_ctx;
    v->pending=false;
    if (a->hal->bot_clear) a->hal->bot_clear();
}
static void finish(nexa_ui_app_t *a,uint64_t now) {
    bot_view_t *v=a->screen_ctx;
    const nexa_hal_t *h=a->hal;
    uint32_t bytes=0;
    const uint8_t *pcm=NULL;
    v->recording=false;
    if (h->audio_voice_stop(h->ctx,&bytes)==NEXA_OK) h->bot_pcm(&pcm,&bytes);
    if (!pcm || bytes<6400 || bytes>320000 || bytes%2) answer(v,"Không có âm thanh. Thử lại nhé.");
    else if (v->online) {
        v->pending=true;
        answer(v,"Đã thu. Bấm Gửi để gửi âm thanh tới API, hoặc Hủy để xóa.");
    } else local(a,(const int16_t*)pcm,bytes/2,now);
    if (!v->pending) clear_clip(a);
    v->teach=-1;
    render(a);
}
static void start(nexa_ui_app_t *a,int teach) {
    bot_view_t *v=a->screen_ctx;
    const nexa_hal_t *h=a->hal;
    if (v->online && !bot_valid(&v->cfg)) { answer(v,"Mở API để lưu URL, model và khóa trước nhé."); return; }
    if (!h->audio_voice_start || !h->audio_voice_stop || !h->audio_voice_status || !h->bot_pcm ||
        !h->bot_clear || a->clock.alarm_ringing || h->audio_voice_start(h->ctx)!=NEXA_OK) {
        answer(v,"Mic bận hoặc chưa sẵn sàng. Dừng nhạc và ghi âm trước nhé."); return;
    }
    v->recording=true; v->teach=teach; v->loud=0; v->noise=2;
    v->start=h->monotonic_ms(h->ctx); v->last_sound=v->start;
    answer(v,teach>=0 ? phrase[teach] : "Tớ đang nghe. Ngừng nói hoặc bấm Xong.");
    render(a);
}
static void send_clip(nexa_ui_app_t *a) {
    bot_view_t *v=a->screen_ctx;
    const nexa_hal_t *h=a->hal;
    if (!v->online || !v->pending || !bot_valid(&v->cfg)) return;
    nexa_wifi_status_t wifi={0};
    if (h->wifi_get_status) h->wifi_get_status(h->ctx,&wifi);
    const uint8_t *p=NULL; uint32_t n=0;
    h->bot_pcm(&p,&n);
    if (!wifi.sta_connected) answer(v,"Chưa kết nối Wi-Fi. Bản thu đã xóa.");
    else if (!h->bot_send || !h->bot_result || !h->bot_send(&v->cfg,p,n)) answer(v,"Không gửi được. Kiểm tra API hoặc thử lại sau.");
    else { v->waiting=true; answer(v,"Đang chờ câu trả lời..."); }
    clear_clip(a); render(a);
}
/* Same 16x16 companion as the launcher, drawn at 8 instead of 4 pixels per cell. */
enum { TALK_SCALE=8 };
static void face_draw(nexa_ui_app_t *a,uint64_t now) {
    bot_view_t *v=a->screen_ctx;
    if (!v->sprite) return;
    uint64_t dt=now>=v->face_start?now-v->face_start:0;
    nexa_alpha_state_t state=NEXA_ALPHA_IDLE;
    uint32_t frame=(dt%3600>=3400)?5:0;
    if (v->recording) {
        state=NEXA_ALPHA_RECORDING;
        frame=(dt%1200>=1000);
    } else if (v->waiting) {
        state=NEXA_ALPHA_SCANNING;
        frame=(uint32_t)(dt/240);
    } else if (v->pending) state=NEXA_ALPHA_FOCUS;
    else if (v->mood==PUZZLED) state=NEXA_ALPHA_WARNING;
    else if (v->mood==DELIGHT && dt<3200) {
        state=NEXA_ALPHA_HAPPY;
        frame=(dt%1000>=800);
    } else if (v->mood==REPLY && dt<3200) {
        state=NEXA_ALPHA_SPEAKING;
        frame=(uint32_t)(dt/200);
    }
    /* Launcher uses a card; here the canvas sits directly on the page. */
    nexa_palette_t pal=*nexa_theme_palette(a->settings.theme);
    pal.surface=pal.bg;
    nexa_avatar_draw(a,v->sprite,state,&pal,frame,TALK_SCALE);
}
static void face_build(nexa_ui_app_t *a) {
    bot_view_t *v=a->screen_ctx;
    v->sprite=nexa_alpha_create(a->content_area,TALK_SCALE);
    lv_obj_set_pos(v->sprite,(lv_display_get_horizontal_resolution(NULL)-16*TALK_SCALE)/2,a->portrait?32:6);
    v->face_start=a->hal->monotonic_ms(a->hal->ctx);
    face_draw(a,v->face_start);
}
/* Called only with the LVGL lock. No readback of config over USB. */
static bot_view_t *active_voice(nexa_ui_app_t *a) {
    if (!a || a->current_screen!=NEXA_SCREEN_VOICE || a->wake_guard.asleep) return NULL;
    return a->screen_ctx;
}
bool nexa_bot_usb_ready(nexa_ui_app_t *a) {
    bot_view_t *v=active_voice(a);
    return v && v->page==CONFIG && v->armed_until && a->hal->monotonic_ms(a->hal->ctx)<v->armed_until;
}
bool nexa_bot_usb_saved(nexa_ui_app_t *a) {
    bot_view_t *v=active_voice(a);
    return v && v->saved_until && a->hal->monotonic_ms(a->hal->ctx)<v->saved_until;
}
bool nexa_bot_import(nexa_ui_app_t *a,const char *s) {
    if (!nexa_bot_usb_ready(a) || !s || strncmp(s,"sk-",3)) return false;
    size_t n=strlen(s);
    if (n<32 || n>=sizeof(((bot_api_t *)0)->key) ||
        strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=n) return false;
    bot_view_t *v=a->screen_ctx;
    wipe(&v->edit,sizeof(v->edit));
    strcpy(v->edit.url,"https://api.openai.com/v1/chat/completions");
    strcpy(v->edit.model,"gpt-audio-1.5");
    memcpy(v->edit.key,s,n+1);
    v->armed_until=0; v->imported=true;
    answer(v,"Đã nhận khóa OpenAI. Lưu trên máy không mã hóa, hoặc chọn Dùng tạm.");
    render(a);
    return true;
}
void nexa_bot_tick(nexa_ui_app_t *a,uint64_t now) {
    bot_view_t *v=a->screen_ctx;
    if (!v) return;
    if (v->page==CONFIG && v->armed_until && now>=v->armed_until) {
        v->armed_until=0;
        answer(v,"Đã hết thời gian nhận USB. Chạm Nhận USB để thử lại.");
        render(a);
    }
    if (v->page!=TALK) return;
    const nexa_hal_t *h=a->hal;
    if (v->recording) {
        bool active=false; uint8_t level=0; uint32_t elapsed=0,bytes=0;
        h->audio_voice_status(h->ctx,&active,&elapsed,&level,&bytes);
        uint64_t t=now-v->start;
        if (t<=230 && level<10) v->noise=level;
        if (t>230 && level>=v->noise+3) { v->loud++; v->last_sound=now; }
        if (!active || t>=(v->online ? 9000U : 4000U) || (v->loud && now-v->last_sound>=1000)) { finish(a,now); return; }
        char s[40]; snprintf(s,sizeof(s),"Mic  %u%%   /   %us",level,(unsigned)(t/1000));
        lv_label_set_text(v->caption,s);
    } else if (v->waiting && h->bot_result(v->answer,sizeof(v->answer))) {
        v->waiting=false; v->mood=trouble(v->answer)?PUZZLED:strchr(v->answer,'!')?DELIGHT:REPLY;
        render(a); return;
    }
    face_draw(a,now);
}

enum { MODE=1, API, TRAIN, SPEAK, CANCEL, SAVE, BACK, REMOVE, CLEAR, TEMP, ARM, TEACH=12, EDIT=20 };
static void action(lv_event_t *evt) {
    nexa_ui_app_t *a=lv_event_get_user_data(evt);
    bot_view_t *v=a->screen_ctx;
    int id=(int)(uintptr_t)lv_obj_get_user_data(lv_event_get_current_target(evt));
    if (v->waiting) return;
    bool armed=v->armed_until!=0;
    v->armed_until=0;
    if (id==ARM && v->page==CONFIG) {
        v->saved_until=0;
        if (!armed) v->armed_until=a->hal->monotonic_ms(a->hal->ctx)+90000;
        answer(v,armed?"Đã hủy nhận USB.":"Chờ khóa OpenAI từ Mac trong 90 giây. Chỉ dùng cáp USB tin cậy.");
    } else if (id==CANCEL) {
        if (v->recording) a->hal->audio_voice_stop(a->hal->ctx,NULL);
        v->recording=false; clear_clip(a); v->teach=-1;
        answer(v,"Đã hủy. Không gửi âm thanh.");
    } else if (v->recording) {
        if (id==SPEAK) finish(a,a->hal->monotonic_ms(a->hal->ctx));
        return;
    } else if (v->pending) {
        if (id==SPEAK) send_clip(a);
        return;
    } else if (id==SPEAK) { start(a,-1); return; }
    else if (id==MODE) {
        v->online=!v->online;
        answer(v,v->online ? "Bấm Nói để thu. Chỉ gửi khi cậu bấm Gửi." : "Local: chỉ nhận các câu đã học. Không gửi mạng.");
    } else if (id==TRAIN) {
        v->online=false; v->page=LEARN;
        answer(v,"Chọn câu và đọc mẫu sau khi mic bật. Chỉ lưu đặc trưng âm thanh.");
    } else if (id>=TEACH && id<TEACH+3) {
        v->page=TALK; render(a); start(a,id-TEACH); return;
    } else if (id==CLEAR) {
        bool ok=true;
        for (int i=0;i<3;i++) {
            if (store(a->hal,keys[i],"")) memset(v->refs+i,0,sizeof(bot_sample_t));
            else ok=false;
        }
        answer(v,ok?"Đã xóa mẫu.":"Không thể xóa hết mẫu.");
    } else if (id==API) {
        v->imported=false; v->saved_until=0;
        v->edit=v->cfg;
        wipe(v->edit.key,sizeof(v->edit.key));
        v->page=CONFIG;
        answer(v,"Lưu = khóa không mã hóa. Dùng tạm = đến khi khóa hoặc thoát. Nhập lại khóa khi đổi API.");
    } else if (id>=EDIT && id<EDIT+3) {
        if (v->imported) {
            wipe(v->edit.key,sizeof(v->edit.key)); v->imported=false;
            answer(v,"Đã bỏ khóa USB khi sửa API. Nhập khóa mới.");
        }
        v->field=id-EDIT; v->page=INPUT;
    } else if (id==TEMP) {
        if (!bot_valid(&v->edit)) { answer(v,"Cần HTTPS, model và khóa."); return; }
        v->cfg=v->edit; wipe(&v->edit,sizeof(v->edit)); v->page=TALK;
        answer(v,"Dùng tạm. Khi thoát hoặc khóa, trở về cấu hình đã lưu.");
    } else if (id==SAVE) {
        char buf[640]={0};
        if (!bot_pack(&v->edit,buf)) { answer(v,"Cần URL HTTPS đầy đủ, model và khóa mới."); return; }
        bool ok=store(a->hal,api_key,buf);
        wipe(buf,sizeof(buf));
        if (!ok) { answer(v,"Không xác minh được dữ liệu lưu."); return; }
        v->cfg=v->edit; wipe(&v->edit,sizeof(v->edit)); v->page=TALK;
        if (v->imported) v->saved_until=a->hal->monotonic_ms(a->hal->ctx)+30000;
        answer(v,"Đã lưu API. Chạm Local để chuyển sang Wi-Fi.");
    } else if (id==REMOVE) {
        if (!store(a->hal,api_key,"")) { answer(v,"Không xác minh được việc xóa."); return; }
        wipe(&v->cfg,sizeof(v->cfg)); wipe(&v->edit,sizeof(v->edit)); v->online=false;
        answer(v,"Đã xóa cấu hình API.");
    } else if (id==BACK) {
        wipe(&v->edit,sizeof(v->edit)); v->page=TALK;
        answer(v,"Chạm Nói để bắt đầu.");
    }
    render(a);
}
static void keyboard(lv_event_t *e) {
    nexa_ui_app_t *a=lv_event_get_user_data(e);
    bot_view_t *v=a->screen_ctx;
    if (lv_event_get_code(e)==LV_EVENT_READY) {
        const char *s=lv_textarea_get_text(v->input);
        if (v->field==0) snprintf(v->edit.url,sizeof(v->edit.url),"%s",s);
        if (v->field==1) snprintf(v->edit.model,sizeof(v->edit.model),"%s",s);
        if (v->field==2) snprintf(v->edit.key,sizeof(v->edit.key),"%s",s);
    }
    lv_keyboard_set_textarea(v->kb,NULL);
    lv_textarea_set_text(v->input,"");
    v->page=CONFIG; render(a);
}
static lv_obj_t *label(nexa_ui_app_t *a,lv_obj_t *parent,const char *s,int x,int y,int w) {
    lv_obj_t *l=lv_label_create(parent);
    lv_obj_set_style_text_font(l,&nexa_vi_16,0);
    lv_obj_set_style_text_color(l,nexa_theme_palette(a->settings.theme)->text,0);
    lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_pos(l,x,y); lv_obj_set_width(l,w); lv_label_set_text(l,s);
    return l;
}
static void button(nexa_ui_app_t *a,int id,const char *s,int x,int y,int w,bool strong) {
    const nexa_palette_t *p=nexa_theme_palette(a->settings.theme);
    lv_obj_t *b=lv_button_create(a->content_area);
    nexa_theme_apply_btn(b,p,strong?p->accent_dim:p->surface_alt,strong?p->accent:p->text);
    lv_obj_set_style_pad_all(b,0,0); lv_obj_set_pos(b,x,y); lv_obj_set_size(b,w,44);
    lv_obj_set_user_data(b,(void*)(uintptr_t)id);
    lv_obj_add_event_cb(b,action,LV_EVENT_CLICKED,a);
    lv_obj_t *l=label(a,b,s,0,0,w-6);
    lv_label_set_long_mode(l,LV_LABEL_LONG_DOT); lv_obj_center(l);
}
static void render(nexa_ui_app_t *a) {
    bot_view_t *v=a->screen_ctx;
    lv_obj_t *root=a->content_area;
    lv_obj_clean(root);
    v->sprite=v->reply_box=v->input=v->kb=v->text=NULL;
    const nexa_palette_t *p=nexa_theme_palette(a->settings.theme);
    bool tall=a->portrait;
    if (v->page==TALK) {
        bool free_now=!v->recording && !v->pending && !v->waiting;
        if (free_now) {
            button(a,MODE,v->online?"Wi-Fi":"Local",12,8,tall?78:120,true);
            button(a,API,"API",tall?230:348,8,tall?78:120,false);
        }
        face_build(a);
        v->caption=label(a,root,v->recording?"Đang nghe":v->waiting?"Đang nghĩ":v->pending?"Đã thu":v->online?"Qua API":"Trên mạch",tall?97:5,tall?158:69,126);
        lv_obj_set_style_text_color(v->caption,p->text_muted,0);
        lv_obj_set_style_text_font(v->caption,&nexa_vi_14,0);
        v->reply_box=lv_obj_create(root); lv_obj_remove_style_all(v->reply_box);
        lv_obj_set_pos(v->reply_box,12,tall?186:142); lv_obj_set_size(v->reply_box,tall?296:456,tall?168:78);
        lv_obj_set_style_radius(v->reply_box,16,0);
        lv_obj_set_style_bg_color(v->reply_box,p->surface,0);
        lv_obj_set_style_bg_opa(v->reply_box,LV_OPA_COVER,0);
        lv_obj_set_scroll_dir(v->reply_box,LV_DIR_VER);
        v->text=label(a,v->reply_box,v->answer,9,8,tall?278:438);
        if (free_now) button(a,TRAIN,"Học mẫu",12,tall?388:230,140,false);
        if (!free_now && !v->waiting) button(a,CANCEL,"Hủy",12,tall?388:230,140,false);
        if (!v->waiting) button(a,SPEAK,v->recording?"Xong":v->pending?"Gửi":"Nói",164,tall?388:230,tall?144:152,true);
        if (v->pending) label(a,root,"Qua API",tall?88:322,tall?361:244,145);
        else if (!v->recording && !v->waiting) label(a,root,v->online?"Tối đa 9s":"Tối đa 4s",tall?88:322,tall?361:244,145);
    } else if (v->page==INPUT) {
        label(a,root,fields[v->field],6,15,115);
        v->input=lv_textarea_create(root);
        lv_textarea_set_one_line(v->input,true); lv_obj_set_pos(v->input,126,3); lv_obj_set_size(v->input,tall?184:345,46);
        lv_textarea_set_max_length(v->input,v->field==0?191:v->field==1?95:319);
        lv_textarea_set_accepted_chars(v->input,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:/-_+@=~");
        if (v->field==2) {
            lv_textarea_set_password_mode(v->input,true);
            lv_textarea_set_password_show_time(v->input,0);
        } else lv_textarea_set_text(v->input,v->field?v->edit.model:v->edit.url[0]?v->edit.url:"https://");
        v->kb=lv_keyboard_create(root);
        lv_obj_set_size(v->kb,tall?320:480,tall?286:228); lv_obj_align(v->kb,LV_ALIGN_BOTTOM_MID,0,0);
        lv_keyboard_set_textarea(v->kb,v->input);
        lv_obj_add_event_cb(v->kb,keyboard,LV_EVENT_READY,a);
        lv_obj_add_event_cb(v->kb,keyboard,LV_EVENT_CANCEL,a);
    } else {
        v->text=label(a,root,v->answer,10,6,tall?300:460);
        for (int i=0;i<3;i++) {
            if (v->page==LEARN) {
                button(a,TEACH+i,phrase[i],12,(tall?90:56)+i*55,tall?194:310,true);
                label(a,root,v->refs[i].duration?"Đã học":"Chưa học",tall?209:328,(tall?103:69)+i*55,tall?109:140);
            } else {
                button(a,EDIT+i,fields[i],12,(tall?90:56)+i*55,tall?110:136,false);
                const char *s=i==0?v->edit.url:i==1?v->edit.model:v->edit.key[0]?"********":"";
                lv_obj_t *l=label(a,root,*s?s:"Chạm để nhập",tall?128:154,(tall?102:68)+i*55,tall?182:(i==2?178:308));
                lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);
                lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_LEFT,0);
            }
        }
        if (v->page==CONFIG) {
            button(a,ARM,v->armed_until?"Hủy USB":"Nhận USB",tall?12:336,tall?259:166,136,true);
            button(a,REMOVE,"Xóa API",8,tall?324:230,106,false);
            button(a,TEMP,"Dùng tạm",121,tall?324:230,tall?100:121,true);
            button(a,SAVE,"Lưu",tall?228:248,tall?324:230,tall?84:96,false);
        } else button(a,CLEAR,"Xóa mẫu",12,tall?386:230,138,false);
        button(a,BACK,"Quay lại",tall?186:350,tall?386:230,122,false);
    }
}
void nexa_bot_cancel(nexa_ui_app_t *a,bool leaving) {
    if (!a || a->current_screen!=NEXA_SCREEN_VOICE || !a->screen_ctx) return;
    bot_view_t *v=a->screen_ctx;
    if (v->recording) a->hal->audio_voice_stop(a->hal->ctx,NULL);
    if (v->pending || v->recording) clear_clip(a);
    if (v->kb) lv_keyboard_set_textarea(v->kb,NULL);
    if (v->input) lv_textarea_set_text(v->input,"");
    wipe(v,sizeof(*v));
    if (leaving) return;
    v->teach=-1;
    answer(v,"Đã dừng. Chạm Nói để bắt đầu lại.");
    render(a);
    load(a);
}
void nexa_screen_voice_build(nexa_ui_app_t *a) {
    bot_view_t *v=calloc(1,sizeof(*v));
    if (!v) return;
    a->screen_ctx=v; v->teach=-1; load(a);
    answer(v,"Chào cậu, tớ là Alpha! Chọn Học mẫu để dạy tớ nhận giọng cậu nhé.");
    render(a);
}