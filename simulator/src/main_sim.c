#include "lvgl.h"
#include "src/widgets/buttonmatrix/lv_buttonmatrix_private.h"
#include "nexa_ui/ui_app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern void nexa_sim_hal_init(nexa_hal_t *hal, const char *sd_root, const char *nvs_path,
                              bool sd_enabled, bool audio_enabled);
extern int nexa_write_png_rgb565(const char *path, const uint16_t *rgb565, int width, int height);

static uint16_t g_fb[NEXA_SCREEN_WIDTH * NEXA_SCREEN_HEIGHT];

static uint32_t sim_tick_cb(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL);
}

static void headless_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
    int width = lv_display_get_horizontal_resolution(disp);
    const uint16_t *src = (const uint16_t *)px_map;
    for (int32_t y = area->y1; y <= area->y2; y++) {
        for (int32_t x = area->x1; x <= area->x2; x++) {
            g_fb[(size_t)y * width + (size_t)x] = *src++;
        }
    }
    lv_display_flush_ready(disp);
}

static void pump_lvgl(uint32_t ms) {
    uint32_t elapsed = 0;
    while (elapsed < ms) {
        lv_timer_handler();
        usleep(16000);
        elapsed += 16;
    }
}

static lv_obj_t *find_btn_with_label(lv_obj_t *root, const char *txt) {
    uint32_t cnt = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < cnt; i++) {
        lv_obj_t *ch = lv_obj_get_child(root, (int32_t)i);
        if (lv_obj_check_type(ch, &lv_label_class)) {
            if (strcmp(lv_label_get_text(ch), txt) == 0) {
                return lv_obj_get_parent(ch);
            }
        }
        lv_obj_t *sub = find_btn_with_label(ch, txt);
        if (sub) return sub;
    }
    return NULL;
}

/* Exercise the portrait sensor the way the ES3C35P driver reports it. */
static lv_indev_data_t touch;

static void read_pointer(lv_indev_t *indev, lv_indev_data_t *data) {
    (void)indev;
    data->point = touch.point;
    data->state = touch.state;
}

static void pointer(lv_indev_t *mouse, int x, int y, bool down) {
    switch (lv_display_get_rotation(NULL)) {
        case LV_DISPLAY_ROTATION_0:   touch.point = (lv_point_t){x, y}; break;
        case LV_DISPLAY_ROTATION_90:  touch.point = (lv_point_t){y, 479-x}; break;
        case LV_DISPLAY_ROTATION_180: touch.point = (lv_point_t){319-x, 479-y}; break;
        case LV_DISPLAY_ROTATION_270: touch.point = (lv_point_t){319-y, x}; break;
    }
    touch.state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    lv_indev_read(mouse);
    lv_refr_now(NULL);
}

static void tap(lv_indev_t *mouse, int x, int y) {
    pointer(mouse, x, y, true);
    pointer(mouse, x, y, false);
}

static int save_view(const char *dir, const char *name) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.png", dir, name);
    return nexa_write_png_rgb565(path, g_fb, lv_display_get_horizontal_resolution(NULL),
                                 lv_display_get_vertical_resolution(NULL));
}

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Map test failed at %d: %s\n", __LINE__, #expr); return 1; } } while (0)

static bool wall_ready(void *ctx, int64_t *epoch, bool *synced) {
    (void)ctx; *epoch = 1797685739; *synced = true; return true;
}
static nexa_err_t failed_commit(void *ctx) { (void)ctx; return NEXA_ERR_IO; }
static uint64_t test_now = 1000;
static uint8_t test_bl;
static uint64_t test_ms(void *ctx) { (void)ctx; return test_now; }
static void test_backlight(void *ctx, uint8_t pct) { (void)ctx; test_bl = pct; }

static int probe_mv, lamp_r, lamp_g, lamp_b;
static void observe_lamp(void *ctx, uint8_t r, uint8_t g, uint8_t b) {
    (void)ctx; lamp_r = r; lamp_g = g; lamp_b = b;
}
static bool violet(void) { return lamp_r && !lamp_g && lamp_b; }
static nexa_err_t probe_power(void *ctx, nexa_power_status_t *out) {
    (void)ctx;
    *out = (nexa_power_status_t){.vbat_mv=probe_mv, .before_trim_mv=probe_mv,
                                .adc_calibrated=true, .sample_ms=test_now};
    nexa_power_eval(out);
    return NEXA_OK;
}
static int test_volume, previews, alert_beeps;
static bool test_muted;
static void observe_volume(void *ctx, uint8_t v, bool muted) {
    (void)ctx; test_volume = v; test_muted = muted;
}
static bool preview_busy;
static bool observe_preview(void *ctx) {
    (void)ctx;
    if (preview_busy) return false;
    ++previews;
    return true;
}
static void observe_tone(void *ctx, uint16_t hz, uint16_t ms) {
    (void)ctx; (void)hz; (void)ms; ++alert_beeps;
}
static bool has_codec(void *ctx, char *reason, size_t size) {
    (void)ctx; (void)reason; (void)size; return true;
}
static bool capturing;
static int sends, scans, cleared;
static uint8_t level;
static char saved_example[640], saved_api[640];
static nexa_err_t start_fixture(void *ctx) { (void)ctx; capturing=true; return NEXA_OK; }
static nexa_err_t stop_fixture(void *ctx,uint32_t *size) {
    (void)ctx; capturing=false; if (size) *size=32000; return NEXA_OK;
}
static void status_fixture(void *ctx,bool *on,uint32_t *ms,uint8_t *l,uint32_t *bytes) {
    (void)ctx; *on=capturing; *ms=1000; *l=level; *bytes=32000;
}
static void pcm_fixture(const uint8_t **out,uint32_t *size) {
    static int16_t frames[16000];
    for (int i=0;i<16000;i++) frames[i]=(i%60)*120-3600;
    *out=(uint8_t*)frames; *size=sizeof(frames);
}
static void clear_fixture(void) { cleared++; }
static bool send_fixture(const bot_api_t *cfg,const uint8_t *pcm,size_t len) {
    if (!bot_valid(cfg) || !pcm || len!=32000) return false;
    sends++; return true;
}
static bool recv_fixture(char *out,size_t cap) { snprintf(out,cap,"Test API"); return true; }
static void wifi_fixture(void *ctx,nexa_wifi_status_t *s) { (void)ctx; s->sta_connected=true; }
static nexa_err_t get_fixture(void *ctx,const char *key,char *out,size_t cap) {
    (void)ctx;
    const char *s=!strcmp(key,"alpha_hi")?saved_example:!strcmp(key,"alpha_api1")?saved_api:NULL;
    if (!s) return NEXA_ERR_NOT_FOUND;
    snprintf(out,cap,"%s",s);return NEXA_OK;
}
static nexa_err_t put_fixture(void *ctx,const char *key,const char *text) {
    (void)ctx;
    char *s=!strcmp(key,"alpha_hi")?saved_example:!strcmp(key,"alpha_api1")?saved_api:NULL;
    if (!s) return NEXA_ERR_IO;
    snprintf(s,640,"%s",text);return NEXA_OK;
}
static nexa_err_t commit_fixture(void *ctx) { (void)ctx; return NEXA_OK; }
static int scan_fixture(void *ctx,uint8_t addr) {
    (void)ctx; if (addr<8 || addr>=120 || addr==0x55 || addr==0x18) return -1;
    scans++;return addr==0x3c;
}
static lv_obj_t *child_type(lv_obj_t *parent,const lv_obj_class_t *type) {
    for (unsigned i=0;i<lv_obj_get_child_count(parent);i++) {
        lv_obj_t *o=lv_obj_get_child(parent,(int)i);
        if (lv_obj_check_type(o,type)) return o;
    }
    return NULL;
}
/* The talk sprite is the launcher at 2x, with the page color behind it. */
static bool same_alpha(lv_obj_t *face,nexa_ui_app_t *app,nexa_alpha_state_t state,unsigned frame) {
    if (!face || lv_obj_get_width(face)!=128 || lv_obj_get_height(face)!=128) return false;
    lv_obj_t *ref=nexa_alpha_create(app->content_area,4);
    nexa_palette_t pal=*nexa_theme_palette(app->settings.theme);
    pal.surface=pal.bg;
    nexa_alpha_draw(ref,state,&pal,frame,4);
    lv_draw_buf_t *small=lv_canvas_get_draw_buf(ref), *big=lv_canvas_get_draw_buf(face);
    bool match=small && small->data && big && big->data;
    for (int y=0;y<128 && match;y++) {
        const uint16_t *a=(const uint16_t *)(small->data+(y/2)*small->header.stride);
        const uint16_t *b=(const uint16_t *)(big->data+y*big->header.stride);
        for (int x=0;x<128;x++) if (b[x]!=a[x/2]) { match=false; break; }
    }
    lv_obj_delete(ref);
    return match;
}
static bool city_key(lv_indev_t *mouse,lv_obj_t *kb,const char *txt) {
    lv_buttonmatrix_t *mat=(lv_buttonmatrix_t *)kb;
    lv_area_t box;lv_obj_get_coords(kb,&box);
    for (uint32_t i=0;i<mat->btn_cnt;i++) {
        if(strcmp(lv_buttonmatrix_get_button_text(kb,i),txt))continue;
        lv_area_t a=mat->button_areas[i];
        if(box.x1+a.x1<0 || box.y1+a.y1<0 || box.x1+a.x2>=lv_display_get_horizontal_resolution(NULL) || box.y1+a.y2>=lv_display_get_vertical_resolution(NULL))return false;
        tap(mouse,box.x1+(a.x1+a.x2)/2,box.y1+(a.y1+a.y2)/2);return true;
    }
    return false;
}
static bool use_city;
static bool corrupt_city;
static bool tile_sd(void *p) { (void)p;return true; }
static bool tile_exists(void *p,const char *path) {
    (void)p;return !strncmp(path,"/maps/13/",9) || !strncmp(path,"/maps/14/",9);
}
static nexa_err_t tile_read(void *p,const char *path,size_t offset,uint8_t *buf,
                            size_t len,size_t *got,uint32_t *total) {
    if (use_city && getenv("NEXA_TEST_CITY") && !strcmp(path,"/maps/HCM099.BIN")) {
        FILE *f=fopen(getenv("NEXA_TEST_CITY"),"rb");
        if(!f)return (nexa_err_t)-1;
        fseek(f,0,SEEK_END);*total=(uint32_t)ftell(f);
        fseek(f,(long)offset,SEEK_SET);*got=fread(buf,1,len,f);fclose(f);
        if(corrupt_city && offset>=128 && *got)buf[0]^=1;
        return NEXA_OK;
    }
    if(offset || len!=131072 || !tile_exists(p,path))return (nexa_err_t)-1;
    memset(buf,0x53,len);*got=len;*total=(uint32_t)len;return NEXA_OK;
}
static int test_map(nexa_hal_t *hal, const char *dir) {
    lv_display_t *disp = lv_display_create(320, 480);
    static uint16_t buf[480 * 20];
    lv_display_set_buffers(disp, buf, NULL, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, headless_flush_cb);
    lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_270);
    lv_indev_t *mouse = lv_indev_create();
    lv_indev_set_type(mouse, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(mouse, read_pointer);
    lv_indev_set_mode(mouse, LV_INDEV_MODE_EVENT);
    hal->monotonic_ms = test_ms;
    hal->set_backlight = test_backlight;
    nexa_ui_app_t app;
    nexa_ui_init(&app, hal);
    nexa_ui_navigate(&app, NEXA_SCREEN_LAUNCHER);
    lv_refr_now(NULL);
    CHECK(save_view(dir, "launcher") == 0);
    tap(mouse,30,17);CHECK(lv_display_get_horizontal_resolution(NULL)==320);
    CHECK(save_view(dir,"home-tall")==0);
    tap(mouse,156,326);
    CHECK(app.current_screen==NEXA_SCREEN_MAP);
    CHECK(save_view(dir,"map-direct-tall")==0);
    CHECK(find_btn_with_label(app.content_area,"Places"));
    CHECK(lv_display_get_horizontal_resolution(NULL)==320);
    tap(mouse,27,25);CHECK(app.current_screen==NEXA_SCREEN_LAUNCHER);
    static const struct {nexa_screen_id_t screen; const char *name;} portrait_apps[]={
        {NEXA_SCREEN_CLOCK,"clock"},{NEXA_SCREEN_WIFI,"wifi"},{NEXA_SCREEN_I2C,"i2c"},
        {NEXA_SCREEN_MUSIC,"music"},{NEXA_SCREEN_RECORDER,"record"},{NEXA_SCREEN_FILES,"files"},
        {NEXA_SCREEN_SETTINGS,"settings"},{NEXA_SCREEN_DIAG,"diag"},{NEXA_SCREEN_ABOUT,"about"},
        {NEXA_SCREEN_TOUCH_TEST,"touch"}};
    for(size_t i=0;i<sizeof(portrait_apps)/sizeof(portrait_apps[0]);++i){
        nexa_ui_navigate(&app,portrait_apps[i].screen);lv_refr_now(NULL);
        CHECK(app.current_screen==portrait_apps[i].screen);
        CHECK(lv_display_get_horizontal_resolution(NULL)==320);
        char file[36];snprintf(file,sizeof file,"tall-%s",portrait_apps[i].name);
        CHECK(save_view(dir,file)==0);
        if (app.current_screen==NEXA_SCREEN_ABOUT) {
            lv_obj_t *card=lv_obj_get_child(app.content_area,0);
            CHECK(lv_obj_get_width(lv_obj_get_child(card,0))<=lv_obj_get_content_width(card));
        }
        if (app.current_screen==NEXA_SCREEN_WIFI) {
            tap(mouse,90,58);CHECK(save_view(dir,"tab-rf")==0);
            tap(mouse,148,58);CHECK(save_view(dir,"tab-net")==0);
            tap(mouse,212,58);CHECK(save_view(dir,"tab-ap")==0);
            tap(mouse,25,58);tap(mouse,233,98);
            CHECK(save_view(dir,"tab-join")==0);
            nexa_ui_navigate(&app,NEXA_SCREEN_WIFI);lv_refr_now(NULL);
        }
        if (app.current_screen==NEXA_SCREEN_CLOCK) {
            tap(mouse,155,57);CHECK(save_view(dir,"tab-alarm")==0);
            tap(mouse,266,57);CHECK(save_view(dir,"tab-sw")==0);
        }
        if (app.current_screen==NEXA_SCREEN_SETTINGS) {
            tap(mouse,86,444);CHECK(save_view(dir,"tab-aod")==0);
            CHECK(find_btn_with_label(app.content_area,"Calibrate"));
            tap(mouse,76,348);CHECK(find_btn_with_label(app.content_area,"Reset offset"));
            CHECK(save_view(dir,"tab-meter")==0);
        }
        for(uint32_t j=0;j<lv_obj_get_child_count(app.content_area);j++){
            lv_obj_t *node=lv_obj_get_child(app.content_area,(int32_t)j);
            if(lv_obj_has_flag(node,LV_OBJ_FLAG_HIDDEN))continue;
            lv_area_t a;lv_obj_get_coords(node,&a);
            if(a.x1<0||a.x2>=320||a.y1<0||a.y2>=480)fprintf(stderr,"%s: child %u x=%d..%d y=%d..%d\n",file,(unsigned)j,(int)a.x1,(int)a.x2,(int)a.y1,(int)a.y2);
            CHECK(a.x1>=0 && a.x2<320 && a.y1>=0 && a.y2<480);
        }
    }
    nexa_ui_navigate(&app,NEXA_SCREEN_LAUNCHER);lv_refr_now(NULL);
    puts("[PASS] Portrait entry: direct Map and all Standard utilities");
    tap(mouse,45,100);CHECK(app.current_screen==NEXA_SCREEN_VOICE);
    CHECK(lv_display_get_horizontal_resolution(NULL)==320);
    CHECK(save_view(dir,"alpha-tall")==0);
    tap(mouse,268,64);CHECK(find_btn_with_label(app.content_area,"Nhận USB"));
    CHECK(save_view(dir,"api-tall")==0);
    tap(mouse,30,17);CHECK(app.current_screen==NEXA_SCREEN_LAUNCHER);
    tap(mouse,30,17);CHECK(lv_display_get_horizontal_resolution(NULL)==480);
    puts("[PASS] Standard portrait home, Alpha, API and return");
    CHECK(find_btn_with_label(app.content_area, "Radxa USB"));
    tap(mouse,70,208);
    CHECK(find_btn_with_label(app.content_area,"Radxa Zero 3W"));
    CHECK(save_view(dir,"mirror-wait")==0);
    uint32_t prev_frame, epoch = nexa_mirror_get(&app,&prev_frame);
    CHECK(epoch && !prev_frame);
    pointer(mouse,420,15,true);test_now+=2000;pointer(mouse,420,15,false);
    CHECK(app.current_screen==NEXA_SCREEN_LAUNCHER);
    lv_refr_now(NULL);tap(mouse,70,208);lv_refr_now(NULL);
    CHECK(nexa_mirror_get(&app,&prev_frame)!=epoch);
    epoch=nexa_mirror_get(&app,&prev_frame);
    CHECK(epoch && !prev_frame);
    static uint16_t example[480*320];
    for (int i=0;i<480*320;i++) example[i]=(i%480)<240 ? 0xf800 : 0x07e0;
    CHECK(!nexa_mirror_present(&app,epoch+1,9,example,sizeof(example)));
    CHECK(!nexa_mirror_present(&app,epoch,9,example,sizeof(example)-1));
    CHECK(nexa_mirror_present(&app,epoch,9,example,sizeof(example)));
    CHECK(nexa_mirror_get(&app,&prev_frame)==epoch && prev_frame==9);
    lv_refr_now(NULL);
    CHECK(save_view(dir,"mirror-frame")==0);
    tap(mouse,150,121);
    CHECK(app.current_screen==NEXA_SCREEN_MIRROR);
    nexa_gesture_t g;
    CHECK(nexa_mirror_pop(&app,epoch,&g) && g.x==150 && g.y==121 && g.kind=='C');
    pointer(mouse,230,150,true); test_now+=650; pointer(mouse,230,150,false);
    CHECK(nexa_mirror_pop(&app,epoch,&g) && g.kind=='R');
    pointer(mouse,60,210,true);pointer(mouse,63,55,true);pointer(mouse,63,55,false);
    CHECK(nexa_mirror_pop(&app,epoch,&g) && g.kind=='S' && g.to_y==55);
    pointer(mouse,60,210,true);pointer(mouse,250,215,true);pointer(mouse,250,215,false);
    CHECK(nexa_mirror_pop(&app,epoch,&g) && g.kind=='D' && g.to_x==250);
    tap(mouse,130,121);tap(mouse,130,122);
    CHECK(nexa_mirror_pop(&app,epoch,&g) && g.kind=='C');
    CHECK(nexa_mirror_pop(&app,epoch,&g) && g.kind=='C');
    tap(mouse,60,130); test_now+=2200;
    CHECK(!nexa_mirror_pop(&app,epoch,&g));
    tap(mouse,409,15);
    pointer(mouse,420,15,true);test_now+=1999;pointer(mouse,420,15,false);
    pointer(mouse,420,15,true);pointer(mouse,220,125,true);test_now+=2200;pointer(mouse,420,15,false);
    CHECK(app.current_screen==NEXA_SCREEN_MIRROR && !nexa_mirror_pop(&app,epoch,&g));
    pointer(mouse,420,15,true);test_now+=2000;pointer(mouse,420,15,false);
    CHECK(app.current_screen==NEXA_SCREEN_LAUNCHER);
    CHECK(!nexa_mirror_pop(&app,epoch,&g));
    lv_refr_now(NULL);tap(mouse,70,208);lv_refr_now(NULL);
    uint32_t fresh=nexa_mirror_get(&app,&prev_frame);
    CHECK(fresh && fresh!=epoch && !nexa_mirror_present(&app,epoch,22,example,sizeof(example)));
    epoch=fresh;
    tap(mouse,330,14);
    CHECK(lv_display_get_horizontal_resolution(NULL)==320);
    uint32_t portrait=nexa_mirror_get(&app,&prev_frame);
    CHECK((portrait & 0x40000000u) && !prev_frame);
    CHECK(!nexa_mirror_present(&app,epoch,11,example,sizeof(example)));
    CHECK(nexa_mirror_present(&app,portrait,12,example,sizeof(example)));
    lv_refr_now(NULL);tap(mouse,270,421);
    CHECK(nexa_mirror_pop(&app,portrait,&g) && g.x==270 && g.y==421);
    pointer(mouse,249,14,true);test_now+=2050;pointer(mouse,249,14,false);
    CHECK(app.current_screen==NEXA_SCREEN_LAUNCHER && lv_display_get_horizontal_resolution(NULL)==480);
    tap(mouse,70,208);CHECK(lv_display_get_horizontal_resolution(NULL)==320);
    CHECK(save_view(dir,"pocket-tall")==0);
    tap(mouse,165,14);CHECK(lv_display_get_horizontal_resolution(NULL)==480);
    epoch=nexa_mirror_get(&app,&prev_frame);
    CHECK(epoch && !(epoch & 0x40000000u) && !prev_frame);
    puts("[PASS] Tall Pocket: new session, bounds, touch, local hold and rotate back");
    CHECK(nexa_mirror_present(&app,epoch,11,example,sizeof(example)));
    nexa_mirror_tick(&app,test_now+4600);
    CHECK(nexa_mirror_get(&app,&prev_frame)==epoch && !prev_frame);
    lv_refr_now(NULL);
    tap(mouse,230,175);
    CHECK(app.current_screen==NEXA_SCREEN_MIRROR && !nexa_mirror_pop(&app,epoch,&g));
    pointer(mouse,420,15,true);test_now+=2150;pointer(mouse,420,15,false);
    CHECK(app.current_screen==NEXA_SCREEN_LAUNCHER);
    puts("[PASS] Local Standard hold: waiting, connected, 1999ms, slip, stale, offline");
    lv_refr_now(NULL);tap(mouse,70,208);lv_refr_now(NULL);
    CHECK(!nexa_mirror_boot(&app,2999));
    CHECK(nexa_mirror_boot(&app,3000));
    lv_refr_now(NULL);
    CHECK(app.current_screen==NEXA_SCREEN_LAUNCHER);
    CHECK(!nexa_mirror_present(&app,epoch,10,example,sizeof(example)));
    puts("[PASS] USB view: opt-in, frame, stale session, timeout, local exit");
    CHECK(!find_btn_with_label(app.content_area, "Calc"));
    CHECK(find_btn_with_label(app.content_area, "I2C"));
    tap(mouse, 68, 122);
    CHECK(app.current_screen == NEXA_SCREEN_VOICE);
    CHECK(find_btn_with_label(app.content_area, "Học mẫu"));
    CHECK(find_btn_with_label(app.content_area, "Nói"));
    CHECK(find_btn_with_label(app.content_area, "Local"));
    CHECK(save_view(dir,"alpha") == 0);
    lv_obj_t *face=child_type(app.content_area,&lv_canvas_class);
    CHECK(face && lv_canvas_get_draw_buf(face) && lv_canvas_get_draw_buf(face)->data);
    CHECK(*(const uint16_t *)lv_canvas_get_draw_buf(face)->data==
          lv_color_to_u16(nexa_theme_palette(app.settings.theme)->bg));
    CHECK(same_alpha(face,&app,NEXA_ALPHA_IDLE,0));
    puts("[PASS] Alpha pixel: page background, launcher sprite doubled without filtering");
    tap(mouse,415,66);
    CHECK(find_btn_with_label(app.content_area,"API key"));
    CHECK(save_view(dir,"api") == 0);
    tap(mouse,425,296);
    CHECK(find_btn_with_label(app.content_area,"Local"));
    tap(mouse,86,295);
    CHECK(find_btn_with_label(app.content_area, "Mấy giờ rồi?"));
    CHECK(save_view(dir,"teach") == 0);
    nexa_hal_t original=*hal;
    hal->audio_voice_start=start_fixture; hal->audio_voice_stop=stop_fixture;
    hal->audio_voice_status=status_fixture; hal->bot_pcm=pcm_fixture; hal->bot_clear=clear_fixture;
    hal->bot_send=send_fixture; hal->bot_result=recv_fixture; hal->wifi_get_status=wifi_fixture;
    hal->nvs_get_str=get_fixture; hal->nvs_set_str=put_fixture; hal->nvs_commit=commit_fixture;
    hal->i2c_probe=scan_fixture;
    tap(mouse,110,115);
    CHECK(capturing);
    level=40; nexa_bot_tick(&app,test_now+400); level=0; nexa_bot_tick(&app,test_now+1500);
    CHECK(!capturing && cleared==1 && !sends && saved_example[0]);
    nexa_ui_navigate(&app,NEXA_SCREEN_LAUNCHER);
    nexa_ui_navigate(&app,NEXA_SCREEN_VOICE); lv_refr_now(NULL);
    tap(mouse,230,292); CHECK(save_view(dir,"alpha-listen")==0);
    CHECK(same_alpha(child_type(app.content_area,&lv_canvas_class),&app,NEXA_ALPHA_RECORDING,0));
    tap(mouse,230,292);
    CHECK(save_view(dir,"alpha-smile")==0);
    CHECK(same_alpha(child_type(app.content_area,&lv_canvas_class),&app,NEXA_ALPHA_HAPPY,0));
    CHECK(!capturing && !sends && find_btn_with_label(app.content_area,"Chào cậu! Tớ là Alpha. Hôm nay cậu thế nào?"));
    tap(mouse,230,292); CHECK(capturing);
    nexa_bot_tick(&app,test_now+4001);CHECK(!capturing && !sends);
    lv_refr_now(NULL);
    tap(mouse,410,67);
    const char *data[]={"https://example.invalid/v1/chat/completions","demo/audio","test-only"};
    for (int j=0;j<3;j++) {
        tap(mouse,84,112+j*55);
        lv_obj_t *field=child_type(app.content_area,&lv_textarea_class);
        lv_obj_t *keyboard=child_type(app.content_area,&lv_keyboard_class);
        CHECK(field && keyboard);
        if (j==2) CHECK(lv_textarea_get_password_mode(field));
        lv_textarea_set_text(field,data[j]);
        lv_obj_send_event(keyboard,LV_EVENT_READY,NULL);lv_refr_now(NULL);
    }
    CHECK(find_btn_with_label(app.content_area,"Dùng tạm"));
    tap(mouse,290,290); CHECK(saved_api[0]);
    tap(mouse,410,67); tap(mouse,84,222);
    lv_obj_t *key_field=child_type(app.content_area,&lv_textarea_class);
    CHECK(key_field && !lv_textarea_get_text(key_field)[0]);
    lv_textarea_set_text(key_field,"rotate-only");
    lv_obj_send_event(child_type(app.content_area,&lv_keyboard_class),LV_EVENT_READY,NULL);lv_refr_now(NULL);
    tap(mouse,135,290);CHECK(!strstr(saved_api,"rotate-only") && strstr(saved_api,"test-only"));
    CHECK(!capturing && find_btn_with_label(app.content_area,"Dùng tạm. Khi thoát hoặc khóa, trở về cấu hình đã lưu."));
    nexa_ui_navigate(&app,NEXA_SCREEN_VOICE);lv_refr_now(NULL);
    CHECK(find_btn_with_label(app.content_area,"Local"));
    tap(mouse,60,65);tap(mouse,226,287);tap(mouse,226,287);
    CHECK(!sends && find_btn_with_label(app.content_area,"Gửi"));
    tap(mouse,65,288); CHECK(!sends && !capturing);
    tap(mouse,226,287);tap(mouse,226,287);tap(mouse,226,287);
    CHECK(sends==1); CHECK(save_view(dir,"alpha-think")==0);
    CHECK(same_alpha(child_type(app.content_area,&lv_canvas_class),&app,NEXA_ALPHA_SCANNING,0));
    nexa_bot_tick(&app,test_now+2500);lv_refr_now(NULL);
    CHECK(find_btn_with_label(app.content_area,"Test API"));
    CHECK(save_view(dir,"alpha-reply")==0);
    face=child_type(app.content_area,&lv_canvas_class);
    CHECK(!same_alpha(face,&app,NEXA_ALPHA_IDLE,0));
    nexa_bot_tick(&app,test_now+240);lv_refr_now(NULL);
    CHECK(same_alpha(face,&app,NEXA_ALPHA_IDLE,0));
    nexa_bot_tick(&app,test_now+480);lv_refr_now(NULL);
    CHECK(!same_alpha(face,&app,NEXA_ALPHA_IDLE,0));
    nexa_bot_tick(&app,test_now+4000);lv_refr_now(NULL);
    CHECK(same_alpha(face,&app,NEXA_ALPHA_IDLE,0));
    CHECK(find_btn_with_label(app.content_area,"Test API"));
    puts("[PASS] Pixel reply: open, close, open, idle; answer remains visible");
    tap(mouse,226,287);CHECK(capturing);
    nexa_ui_toggle_screen_off(&app); CHECK(!capturing && sends==1);
    CHECK(app.wake_guard.asleep);
    nexa_ui_toggle_screen_off(&app);
    CHECK(app.current_screen==NEXA_SCREEN_VOICE && !app.wake_guard.asleep);
    lv_refr_now(NULL);
    CHECK(find_btn_with_label(app.content_area,"Local"));
    /* Synthetic input only. No remote reads of this credential. */
    char fake[201]; memset(fake,'x',200);memcpy(fake,"sk-",3);fake[200]=0;
    CHECK(!nexa_bot_usb_ready(&app));
    CHECK(!nexa_bot_import(&app,fake));
    tap(mouse,410,67);
    CHECK(find_btn_with_label(app.content_area,"Nhận USB"));
    tap(mouse,390,220);CHECK(nexa_bot_usb_ready(&app));
    CHECK(!nexa_bot_import(&app,"short"));
    test_now+=91000; nexa_bot_tick(&app,test_now);lv_refr_now(NULL);
    CHECK(!nexa_bot_usb_ready(&app) && !nexa_bot_import(&app,fake));
    tap(mouse,390,220);CHECK(nexa_bot_usb_ready(&app));
    nexa_bot_cancel(&app,false);CHECK(!nexa_bot_import(&app,fake));lv_refr_now(NULL);
    tap(mouse,410,67);tap(mouse,390,220);
    CHECK(nexa_bot_import(&app,fake));lv_refr_now(NULL);
    CHECK(!nexa_bot_import(&app,fake) && !find_btn_with_label(app.content_area,fake));
    CHECK(find_btn_with_label(app.content_area,"gpt-audio-1.5") && !strstr(saved_api,fake));
    CHECK(save_view(dir,"alpha-usb")==0);
    tap(mouse,290,290);
    CHECK(strstr(saved_api,fake) && strstr(saved_api,"https://api.openai.com/v1/chat/completions|") && sends==1);
    CHECK(nexa_bot_usb_saved(&app));
    puts("[PASS] Alpha USB: physical opt-in, expiry, cancel, fixed host, masked, local save, no send");
    nexa_ui_navigate(&app,NEXA_SCREEN_I2C);lv_refr_now(NULL);tap(mouse,243,273);
    CHECK(scans==110 && find_btn_with_label(app.content_area,"0x3C "));
    CHECK(save_view(dir,"bus-test")==0);
    *hal=original;
    printf("[PASS] Bot: learn, reload, silence stop, local, HTTPS opt-in, cancel, lock, I2C exclusions\n");

    nexa_ui_navigate(&app, NEXA_SCREEN_LAUNCHER);
    lv_refr_now(NULL);
    tap(mouse, 300, 180);
    CHECK(app.current_screen == NEXA_SCREEN_MAP);
    nexa_hal_t initial=*hal;
    hal->sd_is_mounted=tile_sd;hal->sd_file_exists=tile_exists;hal->sd_read_file_chunk=tile_read;
    nexa_ui_navigate(&app,NEXA_SCREEN_MAP);lv_refr_now(NULL);
    tap(mouse,190,24);CHECK(find_btn_with_label(app.content_area,"OSM z13"));
    tap(mouse,449,160);CHECK(find_btn_with_label(app.content_area,"OSM z14"));
    tap(mouse,449,160);CHECK(find_btn_with_label(app.content_area,"OSM z14 MAX"));
    tap(mouse,118,130);CHECK(find_btn_with_label(app.content_area,"OSM z14"));
    CHECK(g_fb[167*480+240]==lv_color_to_u16(lv_color_white()));
    tap(mouse,450,24);CHECK(lv_display_get_horizontal_resolution(NULL)==320);
    tap(mouse,90,24);CHECK(find_btn_with_label(app.content_area,"OSM SD"));
    if (getenv("NEXA_TEST_CITY")) {
        use_city=true;corrupt_city=true;
        nexa_ui_navigate(&app,NEXA_SCREEN_MAP);lv_refr_now(NULL);
        tap(mouse,190,24);CHECK(find_btn_with_label(app.content_area,"OSM z13"));
        corrupt_city=false;
        puts("[PASS] City: bad index falls back to original SD tiles");
        nexa_ui_navigate(&app,NEXA_SCREEN_MAP);lv_refr_now(NULL);
        tap(mouse,190,24);
        CHECK(find_btn_with_label(app.content_area,"OSM z17"));
        CHECK(save_view(dir,"city17")==0);
        tap(mouse,449,160);CHECK(find_btn_with_label(app.content_area,"OSM z18"));
        CHECK(save_view(dir,"city18")==0);
        tap(mouse,450,24);CHECK(lv_display_get_horizontal_resolution(NULL)==320);
        CHECK(save_view(dir,"city-tall")==0);
        tap(mouse,289,139);CHECK(find_btn_with_label(app.content_area,"OSM z17"));
        pointer(mouse,222,207,true);pointer(mouse,96,177,true);pointer(mouse,96,177,false);
        CHECK(find_btn_with_label(app.content_area,"OSM z17"));
        for(int orientation=0;orientation<2;orientation++) {
            CHECK(find_btn_with_label(app.content_area,"Tìm"));tap(mouse,36,72);
            lv_obj_t *keys=child_type(lv_obj_get_child(app.content_area,-1),&lv_keyboard_class);CHECK(keys);
            CHECK(save_view(dir,orientation?"city-keys":"city-keys-tall")==0);
            for(const char *q="cho ben thanh";*q;q++)CHECK(city_key(mouse,keys,(char[]){*q,0}));
            CHECK(city_key(mouse,keys,LV_SYMBOL_OK));lv_refr_now(NULL);
            CHECK(save_view(dir,orientation?"city-hits":"city-hits-tall")==0);
            lv_obj_t *result=find_btn_with_label(lv_obj_get_child(app.content_area,-1),"Chợ Bến Thành");CHECK(result);
            lv_area_t hit;lv_obj_get_coords(result,&hit);CHECK(hit.y1>=46&&hit.y2<lv_display_get_vertical_resolution(NULL));
            tap(mouse,(hit.x1+hit.x2)/2,(hit.y1+hit.y2)/2);
            CHECK(find_btn_with_label(app.content_area,"OSM z18"));
            CHECK(save_view(dir,orientation?"city-pin":"city-pin-tall")==0);
            int w=lv_display_get_horizontal_resolution(NULL),h=lv_display_get_vertical_resolution(NULL);
            CHECK(g_fb[((h+48)/2-17)*w+w/2]==lv_color_to_u16(lv_color_white()));
            if(!orientation)tap(mouse,292,24);
        }
        puts("[PASS] City search: keyboard, space, OK, Chợ Bến Thành and pin x2");
        puts("[PASS] City: real offline pack, native zoom, portrait and drag");
    }
    *hal=initial;nexa_ui_navigate(&app,NEXA_SCREEN_MAP);lv_refr_now(NULL);
    puts("[PASS] Map: pin tip, native SD zoom cap, tap to center, portrait OSM switch");
    CHECK(save_view(dir, "map") == 0);
    tap(mouse,100,159);
    CHECK(g_fb[167*480+240]==lv_color_to_u16(lv_color_white()));
    tap(mouse,390,25);
    tap(mouse, 233, 104);
    CHECK(find_btn_with_label(app.content_area, "Ha Noi   21.025 N   105.841 E"));
    tap(mouse, 390, 25);
    tap(mouse, 335, 25);
    CHECK(save_view(dir, "map_places") == 0);
    tap(mouse, 378, 24);
    CHECK(find_btn_with_label(app.content_area, "Places   2 / 8"));
    tap(mouse, 110, 74);
    CHECK(find_btn_with_label(app.content_area, "Offline 4x"));
    CHECK(save_view(dir, "map_detail") == 0);
    CHECK(g_fb[167*480+240]==lv_color_to_u16(lv_color_white()));
    tap(mouse, 449, 160);
    CHECK(find_btn_with_label(app.content_area, "Offline 8x"));
    static uint16_t before[480*320];
    memcpy(before, g_fb, sizeof(before));
    pointer(mouse, 200, 170, true);
    pointer(mouse, 260, 140, true);
    pointer(mouse, 260, 140, false);
    CHECK(memcmp(before, g_fb, sizeof(before)) != 0);
    tap(mouse, 447, 212);
    CHECK(find_btn_with_label(app.content_area, "Offline 4x"));
    tap(mouse, 390, 25);
    CHECK(find_btn_with_label(app.content_area, "Offline 1x"));
    for (int k = 0; k < 5; ++k) {
        tap(mouse, lv_display_get_horizontal_resolution(NULL)-25, 24);
        CHECK(lv_display_get_rotation(NULL) == (lv_display_rotation_t)(k % 4));
        CHECK(lv_display_get_horizontal_resolution(NULL) == (k%2 ? 480 : 320));
        if (k == 0) CHECK(save_view(dir, "map_portrait") == 0);
    }
    tap(mouse, 174, 24);
    tap(mouse, 25, 23);
    CHECK(find_btn_with_label(app.content_area, "Places   1 / 8"));
    tap(mouse, 25, 23);
    CHECK(find_btn_with_label(app.content_area, "Places   8 / 8"));
    tap(mouse, 282, 24);
    tap(mouse, 24, 24);
    CHECK(app.current_screen == NEXA_SCREEN_LAUNCHER);
    CHECK(lv_display_get_rotation(NULL) == LV_DISPLAY_ROTATION_270);
    nexa_ui_navigate(&app, NEXA_SCREEN_SETTINGS);
    lv_refr_now(NULL);
    CHECK(save_view(dir, "settings") == 0);
    hal->audio_set_volume = observe_volume;
    hal->audio_play_beep = observe_tone;
    hal->audio_preview = observe_preview;
    hal->audio_is_available = has_codec;
    CHECK(app.settings.volume_pct == 75 && !app.settings.audio_muted);
    tap(mouse, 40, 223);
    CHECK(app.settings.volume_pct == 70 && test_volume == 70 && !test_muted);
    tap(mouse, 249, 223);
    CHECK(test_volume == 75 && app.settings.volume_pct == 75);
    nexa_err_t (*good_commit)(void *) = hal->nvs_commit;
    hal->nvs_commit = failed_commit;
    tap(mouse, 40, 223);
    CHECK(app.settings.volume_pct == 75 && test_volume == 75);
    hal->nvs_commit = good_commit;
    for (int i=0; i<17; ++i) tap(mouse, 40, 223);
    CHECK(test_volume == 0 && test_muted && !app.settings.audio_muted);
    tap(mouse, 335, 154);
    CHECK(previews == 0);
    tap(mouse, 249, 223);
    tap(mouse, 50, 273);
    CHECK(test_volume == 5 && test_muted && app.settings.audio_muted);
    tap(mouse, 249, 223);
    tap(mouse, 335, 154);
    CHECK(test_volume == 10 && test_muted && previews == 0);
    nexa_settings_t saved_sound;
    nexa_settings_load(hal, &saved_sound);
    CHECK(saved_sound.audio_muted && saved_sound.volume_pct == 10);
    tap(mouse, 50, 273);
    tap(mouse, 335, 154);
    CHECK(!alert_beeps && previews == 1 && !test_muted);
    preview_busy = true;
    tap(mouse, 335, 154);
    CHECK(!alert_beeps && previews == 1 && find_btn_with_label(app.content_area, "Đang bận"));
    preview_busy = false;
    for (int i=0; i<21; ++i) tap(mouse, 249, 223);
    CHECK(test_volume == 100 && !test_muted && previews == 1);
    pointer(mouse, 205, 232, true);
    pointer(mouse, 145, 232, true);
    pointer(mouse, 145, 232, false);
    CHECK(test_volume >= 45 && test_volume <= 55);
    nexa_settings_load(hal, &saved_sound);
    CHECK(!saved_sound.audio_muted && saved_sound.volume_pct == test_volume);
    puts("[PASS] speaker +/- limits, slider, mute, opt-in preview, rollback and reload");
    nexa_err_t (*saved_power)(void *, nexa_power_status_t *) = hal->power_get_status;
    hal->power_get_status = probe_power;
    hal->set_rgb = observe_lamp;
    const char *outcomes[] = {"Điện áp tăng", "Ít thay đổi", "Điện áp giảm"};
    for (int j=0; j<3; ++j) {
        probe_mv = 3890;
        tap(mouse, 422, 156);
        CHECK(violet());
        for (int i=1; i<=90; ++i) {
            test_now += 1000;
            probe_mv = 3890 + (1-j) * (i / 3);
            nexa_ui_tick(&app);
            CHECK(!app.wake_guard.asleep);
            if (i == 35 && j == 0) {
                lv_refr_now(NULL);
                CHECK(save_view(dir, "led-run") == 0);
            }
        }
        CHECK(!violet() && find_btn_with_label(app.content_area, outcomes[j]));
        if (!j) {
            lv_refr_now(NULL);
            CHECK(save_view(dir, "led-result") == 0);
        }
        tap(mouse, 405, 60);
    }
    tap(mouse, 422, 156);
    CHECK(violet());
    tap(mouse, 405, 60);
    CHECK(!violet());
    tap(mouse, 422, 156);
    CHECK(violet());
    probe_mv = -1;
    test_now += 1200;
    nexa_ui_tick(&app);
    CHECK(!violet() && find_btn_with_label(app.content_area, "Lỗi ADC"));
    tap(mouse, 405, 60);
    probe_mv = 3900;
    app.auto_rules_mask &= ~NEXA_RULE_ALARM_RGB;
    tap(mouse, 422, 156);
    CHECK(violet());
    app.clock.alarm_ringing = true;
    test_now += 1000;
    nexa_ui_tick(&app);
    CHECK(!violet());
    app.clock.alarm_ringing = false;
    tap(mouse, 405, 60);
    probe_mv = 3450;
    tap(mouse, 422, 156);
    CHECK(!violet() && lamp_r && find_btn_with_label(app.content_area, "Pin yếu"));
    tap(mouse, 405, 60);
    probe_mv = 3900;
    tap(mouse, 422, 156);
    CHECK(violet());
    test_now += 5000;
    nexa_ui_tick(&app);
    CHECK(!violet() && find_btn_with_label(app.content_area, "Đã dừng"));
    tap(mouse, 405, 60);
    probe_mv = 3900;
    tap(mouse, 422, 156);
    CHECK(violet());
    nexa_ui_toggle_screen_off(&app);
    CHECK(!violet() && app.wake_guard.asleep);
    nexa_ui_toggle_screen_off(&app);
    nexa_ui_navigate(&app, NEXA_SCREEN_SETTINGS);
    lv_refr_now(NULL);
    tap(mouse, 422, 156);
    CHECK(violet());
    nexa_ui_navigate(&app, NEXA_SCREEN_LAUNCHER);
    CHECK(!violet());
    nexa_ui_sample_power(&app, test_now);
    app.last_power.voltage_rising = true;
    nexa_ui_tick(&app);
    CHECK(lamp_r && !lamp_g && !lamp_b);
    test_now += 600;
    nexa_ui_tick(&app);
    CHECK(!lamp_r && !lamp_g && !lamp_b);
    hal->power_get_status = saved_power;
    nexa_ui_navigate(&app, NEXA_SCREEN_SETTINGS);
    lv_refr_now(NULL);
    puts("[PASS] 90s LED check, rising/steady/falling, cancel, ADC error, lock and exit");
    tap(mouse, 230, 273);
    CHECK(app.wake_guard.asleep && app.idle_mode == NEXA_AOD_ECO && test_bl == 3);
    CHECK(!strcmp(lv_label_get_text(app.aod.face), "--:--"));
    CHECK(save_view(dir, "aod-unset") == 0);
    hal->net_get_wall_epoch = wall_ready;
    nexa_ui_tick(&app);
    CHECK(!strcmp(lv_label_get_text(app.aod.face), "20:08"));
    lv_refr_now(NULL);
    CHECK(save_view(dir, "aod") == 0);
    CHECK(app.clock.ntp_synced);
    test_now += 1000;
    nexa_ui_tick(&app);
    CHECK(!strcmp(lv_label_get_text(app.aod.face), "20:09"));
    CHECK(!nexa_ui_on_touch_activity(&app, true));
    CHECK(app.wake_guard.asleep && test_bl == 3);
    test_now += 65;
    CHECK(!nexa_ui_on_touch_activity(&app,false));
    test_now += 130;
    CHECK(!nexa_ui_on_touch_activity(&app,true));
    CHECK(!app.wake_guard.asleep && test_bl > 3);
    nexa_ui_tick(&app);
    CHECK(!nexa_ui_on_touch_activity(&app, true));
    CHECK(!nexa_ui_on_touch_activity(&app, false));
    CHECK(nexa_ui_on_touch_activity(&app, true));
    nexa_ui_on_touch_activity(&app, false);
    test_now += 60000;
    nexa_ui_tick(&app);
    CHECK(app.wake_guard.asleep && app.idle_mode == NEXA_AOD_ECO && test_bl == 3);
    test_now += 14999;
    nexa_ui_tick(&app);
    CHECK(test_bl == 3);
    ++test_now;
    nexa_ui_tick(&app);
    CHECK(test_bl == 0 && app.wake_guard.asleep);
    CHECK(!nexa_ui_on_touch_activity(&app,true));
    test_now += 600; CHECK(!nexa_ui_on_touch_activity(&app,true));
    test_now += 55; CHECK(!nexa_ui_on_touch_activity(&app,false));
    test_now += 180; CHECK(!nexa_ui_on_touch_activity(&app,true));
    CHECK(app.wake_guard.asleep && !test_bl);
    test_now += 40; CHECK(!nexa_ui_on_touch_activity(&app,false));
    test_now += 10; CHECK(!nexa_ui_on_touch_activity(&app,true));
    test_now += 40; CHECK(!nexa_ui_on_touch_activity(&app,false));
    test_now += 900; CHECK(!nexa_ui_on_touch_activity(&app,true));
    CHECK(app.wake_guard.asleep && !test_bl);
    test_now += 50; CHECK(!nexa_ui_on_touch_activity(&app,false));
    test_now += 150; CHECK(!nexa_ui_on_touch_activity(&app,true));
    CHECK(!nexa_ui_on_touch_activity(&app,false));
    puts("[PASS] Dark: single, hold, bounce and stale rejected; double consumed");
    CHECK(test_bl > 3 && !app.wake_guard.asleep);
    puts("[PASS] Smart lock, minute rollover, wake gesture, idle Eco deadline");
    CHECK(nexa_ui_on_touch_activity(&app, true));
    pointer(mouse, 50, 273, true);
    bool muted_before = app.settings.audio_muted;
    nexa_ui_toggle_screen_off(&app);
    test_now += 1000;
    CHECK(!nexa_ui_on_touch_activity(&app, true) && app.wake_guard.asleep);
    pointer(mouse, 50, 273, false);
    CHECK(!nexa_ui_on_touch_activity(&app, false) && app.settings.audio_muted == muted_before);
    app.last_power.before_trim_mv = 3650;
    nexa_aod_tick(&app, test_now);
    CHECK(test_bl == 0 && app.idle_mode == NEXA_AOD_OFF);
    nexa_ui_toggle_screen_off(&app);
    nexa_ui_toggle_screen_off(&app);
    CHECK(test_bl == 3);
    app.last_power.vbat_valid = false;
    nexa_aod_tick(&app, test_now);
    CHECK(test_bl == 0 && app.wake_guard.asleep);
    nexa_ui_toggle_screen_off(&app);
    puts("[PASS] held touch, raw low guard and invalid ADC");
    tap(mouse, 334, 286);
    CHECK(find_btn_with_label(app.content_area, "Calibrate"));
    CHECK(save_view(dir, "preferences") == 0);
    nexa_err_t (*commit)(void *) = hal->nvs_commit;
    hal->nvs_commit = failed_commit;
    tap(mouse, 181, 103);
    CHECK(app.settings.aod_mode == NEXA_AOD_SMART);
    hal->nvs_commit = commit;
    tap(mouse, 181, 103);
    CHECK(app.settings.aod_mode == NEXA_AOD_ECO);
    tap(mouse, 301, 103);
    CHECK(app.settings.aod_mode == NEXA_AOD_ALWAYS);
    nexa_ui_toggle_screen_off(&app);
    test_now += 61000;
    nexa_ui_tick(&app);
    CHECK(app.idle_mode == NEXA_AOD_ALWAYS && test_bl == 3);
    nexa_ui_toggle_screen_off(&app);
    tap(mouse, 409, 103);
    CHECK(app.settings.aod_mode == NEXA_AOD_OFF);
    nexa_ui_toggle_screen_off(&app);
    CHECK(test_bl == 0 && app.wake_guard.asleep);
    nexa_ui_toggle_screen_off(&app);
    tap(mouse, 68, 103);
    CHECK(app.settings.aod_mode == NEXA_AOD_SMART);
    tap(mouse, 385, 225);
    CHECK(save_view(dir, "meter") == 0);
    tap(mouse, 399, 185);
    tap(mouse, 383, 273);
    nexa_settings_t check_power;
    nexa_settings_load(hal, &check_power);
    CHECK(check_power.bat_cal_mv == 10 && check_power.aod_mode == NEXA_AOD_SMART);
    CHECK(app.last_power.vbat_mv == 4130 && app.last_power.before_trim_mv == 4120);
    tap(mouse, 385, 225);
    tap(mouse, 399, 185);
    test_now += 60001;
    tap(mouse, 383, 273);
    CHECK(app.settings.bat_cal_mv == 10);
    tap(mouse, 199, 273);
    CHECK(app.settings.bat_cal_mv == 0 && app.last_power.vbat_mv == 4120);
    tap(mouse, 410, 61);
    puts("[PASS] 4 modes, meter, trim readback, stale reference and reset");
    tap(mouse, 380, 210);
    CHECK(lv_display_get_rotation(NULL) == LV_DISPLAY_ROTATION_90);
    nexa_settings_t stored;
    nexa_settings_load(hal, &stored);
    CHECK(stored.flip_screen);
    tap(mouse, 32, 18);
    CHECK(app.current_screen == NEXA_SCREEN_LAUNCHER);
    CHECK(find_btn_with_label(app.content_area, "Radxa USB"));
    tap(mouse,70,208);
    CHECK(find_btn_with_label(app.content_area,"Radxa Zero 3W"));
    CHECK(nexa_mirror_get(&app,&prev_frame) != epoch);
    CHECK(!nexa_mirror_present(&app,epoch,10,example,sizeof(example)));
    nexa_ui_enter_screen_off(&app);
    CHECK(app.current_screen==NEXA_SCREEN_LAUNCHER && !nexa_mirror_get(&app,&prev_frame));
    nexa_ui_wake_screen(&app);
    lv_refr_now(NULL);
    CHECK(!find_btn_with_label(app.content_area, "Calc"));
    CHECK(find_btn_with_label(app.content_area, "I2C"));
    tap(mouse, 68, 122);
    CHECK(app.current_screen == NEXA_SCREEN_VOICE);
    CHECK(find_btn_with_label(app.content_area, "Học mẫu"));
    CHECK(find_btn_with_label(app.content_area, "Nói"));
    CHECK(find_btn_with_label(app.content_area, "Local"));
    CHECK(save_view(dir,"alpha") == 0);
    tap(mouse,415,66);
    CHECK(find_btn_with_label(app.content_area,"API key"));
    CHECK(save_view(dir,"api") == 0);
    tap(mouse,425,296);
    CHECK(find_btn_with_label(app.content_area,"Local"));
    tap(mouse,86,295);
    CHECK(find_btn_with_label(app.content_area, "Mấy giờ rồi?"));
    CHECK(save_view(dir,"teach") == 0);
    nexa_ui_navigate(&app, NEXA_SCREEN_LAUNCHER);
    lv_refr_now(NULL);
    tap(mouse, 300, 180);
    CHECK(app.current_screen == NEXA_SCREEN_MAP);
    tap(mouse, 455, 24);
    CHECK(lv_display_get_rotation(NULL) == LV_DISPLAY_ROTATION_180);
    tap(mouse, 24, 24);
    CHECK(lv_display_get_rotation(NULL) == LV_DISPLAY_ROTATION_90);
    CHECK(app.current_screen == NEXA_SCREEN_LAUNCHER);
    puts("[PASS] Offline map, place picker, zoom, pan, portrait, flip, NVS and raw touch");
    return 0;
}

static void capture_screen(nexa_ui_app_t *app, nexa_screen_id_t scr,
                           const char *dir, const char *filename) {
    nexa_ui_navigate(app, scr);
    pump_lvgl(350);
    lv_refr_now(NULL);

    char out_path[512];
    snprintf(out_path, sizeof(out_path), "%s/%s", dir, filename);
    if (nexa_write_png_rgb565(out_path, g_fb, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT) == 0) {
        printf("[SCREENSHOT] Saved %s\n", out_path);
    } else {
        fprintf(stderr, "[ERROR] Failed to write %s\n", out_path);
    }
}

static int run_headless_screenshots(nexa_hal_t *hal, const char *out_dir) {
    lv_display_t *disp = lv_display_create(NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT);
    static uint16_t draw_buf[NEXA_SCREEN_WIDTH * NEXA_SCREEN_HEIGHT];
    lv_display_set_buffers(disp, draw_buf, NULL, sizeof(draw_buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, headless_flush_cb);

    nexa_ui_app_t app;
    nexa_ui_init(&app, hal);

    /* Capture Launcher, Focus (running test interval), Device, Calculator, Files, Recorder, Settings */
    capture_screen(&app, NEXA_SCREEN_LAUNCHER, out_dir, "launcher.png");

    capture_screen(&app, NEXA_SCREEN_MAP, out_dir, "map.png");

    capture_screen(&app, NEXA_SCREEN_FILES, out_dir, "files.png");
    {
        lv_obj_t *cbtn = find_btn_with_label(app.content_area, LV_SYMBOL_TRASH " Clean");
        if (cbtn) {
            lv_obj_send_event(cbtn, LV_EVENT_CLICKED, NULL);
            pump_lvgl(200);
            lv_refr_now(NULL);
            char fp[512];
            snprintf(fp, sizeof(fp), "%s/files_confirm.png", out_dir);
            if (nexa_write_png_rgb565(fp, g_fb, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT) == 0) {
                printf("[SCREENSHOT] Saved %s\n", fp);
            }
            lv_obj_t *can = find_btn_with_label(app.content_area, "Cancel");
            if (can) {
                lv_obj_send_event(can, LV_EVENT_CLICKED, NULL);
                pump_lvgl(100);
            }
        }
    }
    capture_screen(&app, NEXA_SCREEN_RECORDER, out_dir, "recorder.png");
    capture_screen(&app, NEXA_SCREEN_SETTINGS, out_dir, "settings.png");

    if (hal->nvs_set_str) {
        (void)hal->nvs_set_str(hal->ctx, "wf_s0", "NEXA_Lab_24G");
        (void)hal->nvs_set_str(hal->ctx, "wf_p0", "nexa123456");
    }
    if (hal->wifi_start_scan) (void)hal->wifi_start_scan(hal->ctx);
    capture_screen(&app, NEXA_SCREEN_WIFI, out_dir, "wifi.png");

    /* Verify + Join modal + keyboard alignment via actual button click */
    {
        lv_obj_t *jbtn = find_btn_with_label(app.content_area, "+ Join");
        if (jbtn) {
            lv_obj_send_event(jbtn, LV_EVENT_CLICKED, NULL);
            pump_lvgl(200);
            lv_refr_now(NULL);
            char jp[512];
            snprintf(jp, sizeof(jp), "%s/wifi_join.png", out_dir);
            if (nexa_write_png_rgb565(jp, g_fb, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT) == 0) {
                printf("[SCREENSHOT] Saved %s\n", jp);
            }
        }
    }

    /* Verify Alpha Bot loading card without progress bar overlap */
    nexa_ui_navigate(&app, NEXA_SCREEN_WIFI);
    pump_lvgl(150);
    nexa_loading_box_t lbox;
    nexa_ui_loading_create(&lbox, app.content_area,
                           nexa_theme_palette(app.settings.theme), 286, 146);
    nexa_ui_loading_set(&lbox, true, "Scanning 2.4 GHz CH 1-13...");
    pump_lvgl(240);
    lv_refr_now(NULL);
    {
        char lp[512];
        snprintf(lp, sizeof(lp), "%s/wifi_loading.png", out_dir);
        if (nexa_write_png_rgb565(lp, g_fb, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT) == 0) {
            printf("[SCREENSHOT] Saved %s\n", lp);
        }
    }

    if (hal->net_sync_ntp) (void)hal->net_sync_ntp(hal->ctx);
    capture_screen(&app, NEXA_SCREEN_CLOCK, out_dir, "clock.png");
    capture_screen(&app, NEXA_SCREEN_MUSIC, out_dir, "music.png");
    capture_screen(&app, NEXA_SCREEN_VOICE, out_dir, "voice.png");
    capture_screen(&app, NEXA_SCREEN_I2C, out_dir, "i2c.png");
    capture_screen(&app, NEXA_SCREEN_DIAG, out_dir, "diag.png");

    return 0;
}

int main(int argc, char **argv) {
    const char *test_dir = NULL;
    const char *screenshot_dir = NULL;
    const char *sd_root = "simulator/mock_sdcard";
    const char *nvs_path = ".toolchain/sim_nvs.ini";
    bool sd_enabled = true;
    bool audio_enabled = true;
    bool smoke_gui = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--screenshots") == 0 && i + 1 < argc) {
            screenshot_dir = argv[++i];
        } else if (strcmp(argv[i], "--test-map") == 0 && i + 1 < argc) {
            test_dir = argv[++i];
        } else if (strcmp(argv[i], "--sd-root") == 0 && i + 1 < argc) {
            sd_root = argv[++i];
        } else if (strcmp(argv[i], "--nvs") == 0 && i + 1 < argc) {
            nvs_path = argv[++i];
        } else if (strcmp(argv[i], "--no-sd") == 0) {
            sd_enabled = false;
        } else if (strcmp(argv[i], "--no-audio") == 0) {
            audio_enabled = false;
        } else if (strcmp(argv[i], "--smoke-gui") == 0) {
            smoke_gui = true;
        }
    }

    lv_init();
    lv_tick_set_cb(sim_tick_cb);

    nexa_hal_t hal;
    if (test_dir) {
        char test_nvs[] = "/tmp/nexa-map-XXXXXX";
        int fd = mkstemp(test_nvs);
        if (fd < 0) return 1;
        close(fd);
        nexa_sim_hal_init(&hal, sd_root, test_nvs, false, false);
        int result = test_map(&hal, test_dir);
        unlink(test_nvs);
        return result;
    }
    nexa_sim_hal_init(&hal, sd_root, nvs_path, sd_enabled, audio_enabled);

    if (screenshot_dir != NULL) {
        return run_headless_screenshots(&hal, screenshot_dir);
    }

#ifdef NEXA_HEADLESS
    (void)smoke_gui;
    fprintf(stderr, "Headless build requires --screenshots DIR or --test-map DIR\n");
    return 2;
#else
    /* Interactive SDL2 window */
    lv_display_t *disp = lv_sdl_window_create(NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT);
    lv_sdl_window_set_title(disp, "NEXA ONE Standard v" NEXA_FW_VERSION " (ES3C35P Simulator 480x320)");
    lv_sdl_window_set_zoom(disp, 2);

    lv_indev_t *mouse = lv_sdl_mouse_create();
    (void)mouse;

    nexa_ui_app_t app;
    nexa_ui_init(&app, &hal);

    if (smoke_gui) {
        for (int i = 0; i < 15; i++) {
            lv_timer_handler();
            usleep(16000);
        }
        nexa_ui_navigate(&app, NEXA_SCREEN_LAUNCHER);
        for (int i = 0; i < 15; i++) {
            lv_timer_handler();
            usleep(16000);
        }
        printf("[SMOKE GUI] SDL2 window rendered cleanly\n");
        return 0;
    }

    while (1) {
        uint32_t delay_ms = lv_timer_handler();
        if (delay_ms > 16) delay_ms = 16;
        usleep(delay_ms * 1000U);
    }
    return 0;
#endif
}