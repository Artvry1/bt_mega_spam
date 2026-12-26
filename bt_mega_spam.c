#include "bt_mega_spam.h"

#define TAG "BtMegaSpam"

static const struct {
    const char* label;
    GapAdvPowerLevelInd level;
} powers[] = {
    {"MAX", GapAdvPowerLevel_6dBm},
    {"+4", GapAdvPowerLevel_4dBm},
    {"0", GapAdvPowerLevel_0dBm},
    {"-8", GapAdvPowerLevel_Neg8_85dBm},
    {"-20", GapAdvPowerLevel_Neg19_75dBm},
};
#define POWER_COUNT COUNT_OF(powers)

static const uint16_t intervals[] = {20, 30, 50, 100, 200, 500};
#define INTERVAL_COUNT COUNT_OF(intervals)

/* ---------- drawing helpers ---------- */

static void draw_text_fit(
    Canvas* canvas,
    uint8_t x,
    uint8_t y,
    const char* str,
    uint8_t max_w,
    Font font) {
    canvas_set_font(canvas, font);
    if(canvas_string_width(canvas, str) <= max_w) {
        canvas_draw_str(canvas, x, y, str);
        return;
    }
    char buf[24];
    size_t len = strlen(str);
    if(len > sizeof(buf) - 1) len = sizeof(buf) - 1;
    memcpy(buf, str, len);
    buf[len] = 0;
    while(len > 0 && canvas_string_width(canvas, buf) > max_w) {
        len--;
        buf[len] = 0;
    }
    canvas_draw_str(canvas, x, y, buf);
}

static void draw_bt_rune(Canvas* canvas, uint8_t cx, uint8_t cy) {
    canvas_draw_line(canvas, cx, cy - 7, cx, cy + 7);
    canvas_draw_line(canvas, cx, cy - 7, cx + 4, cy - 3);
    canvas_draw_line(canvas, cx + 4, cy - 3, cx - 4, cy + 3);
    canvas_draw_line(canvas, cx, cy + 7, cx + 4, cy + 3);
    canvas_draw_line(canvas, cx + 4, cy + 3, cx - 4, cy - 3);
}

static void draw_waves(Canvas* canvas, uint8_t cx, uint8_t cy, uint8_t phase) {
    for(uint8_t i = 0; i < 3; i++) {
        uint8_t r = 9 + ((phase + i * 5) % 15);
        canvas_draw_circle(canvas, cx, cy, r);
    }
}

static void draw_battery(Canvas* canvas, uint8_t pct) {
    canvas_draw_frame(canvas, 112, 2, 13, 8);
    canvas_draw_box(canvas, 125, 4, 2, 4);
    uint8_t fill = (pct * 9) / 100;
    if(fill) canvas_draw_box(canvas, 113, 3, fill, 6);
}

/* ---------- draw callback ---------- */

static void draw_callback(Canvas* canvas, void* ctx) {
    SpamApp* app = ctx;
    furi_mutex_acquire(app->mutex, FuriWaitForever);

    bool running = app->running;
    uint8_t mode = app->mode;

    canvas_set_color(canvas, ColorWhite);
    canvas_draw_box(canvas, 0, 0, 128, 64);

    /* header */
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_box(canvas, 0, 0, 128, 12);
    canvas_set_color(canvas, ColorWhite);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 3, 10, "BT MEGA SPAM");
    draw_battery(canvas, furi_hal_power_get_pct());
    canvas_set_color(canvas, ColorBlack);

    /* animated core */
    uint8_t cy = 28;
    if(running) draw_waves(canvas, 18, cy, app->phase);
    draw_bt_rune(canvas, 18, cy);
    if(running) {
        canvas_draw_disc(canvas, 18, cy, 2);
    } else {
        canvas_invert_color(canvas);
        canvas_draw_disc(canvas, 18, cy, 2);
        canvas_invert_color(canvas);
    }

    /* mode */
    char idx[12];
    snprintf(idx, sizeof(idx), "%02u/%02u", mode + 1, payload_mode_count());
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 125, 22, AlignRight, AlignBottom, idx);

    draw_text_fit(canvas, 34, 27, payload_mode_name(mode), 78, FontPrimary);
    draw_text_fit(
        canvas,
        34,
        38,
        running ? "spamming..." : "ready to spam",
        84,
        FontSecondary);

    /* stats line */
    canvas_draw_line(canvas, 3, 43, 125, 43);
    char line[40];
    uint32_t pps = 0;
    if(running && app->start_tick) {
        uint32_t dt = (furi_get_tick() - app->start_tick) / 1000;
        if(dt > 0) pps = app->sent / dt;
    }
    snprintf(
        line,
        sizeof(line),
        "PWR %s  INT %ums  %lup/s",
        powers[app->power].label,
        intervals[app->interval],
        (unsigned long)pps);
    draw_text_fit(canvas, 3, 53, line, 122, FontSecondary);

    /* buttons */
    elements_button_left(canvas, "mode");
    elements_button_center(canvas, running ? "STOP" : "START");
    elements_button_right(canvas, "mode");

    if(running) {
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, 64, 63, AlignCenter, AlignBottom, "");
    }

    furi_mutex_release(app->mutex);
}

/* ---------- worker ---------- */

static int32_t spam_thread(void* ctx) {
    SpamApp* app = ctx;
    uint8_t packet[SPAM_MAX_PACKET];

    while(true) {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        bool running = app->running;
        uint8_t mode = app->mode;
        GapExtraBeaconConfig cfg = app->base_config;
        cfg.adv_power_level = powers[app->power].level;
        uint16_t iv = intervals[app->interval];
        furi_mutex_release(app->mutex);

        if(!running) break;

        uint8_t len = payload_build(mode, packet);

        cfg.min_adv_interval_ms = iv;
        cfg.max_adv_interval_ms = iv + iv / 2;
        furi_hal_random_fill_buf(cfg.address, sizeof(cfg.address));

        if(!furi_hal_bt_extra_beacon_set_config(&cfg)) {
            FURI_LOG_E(TAG, "set_config failed");
        }
        if(!furi_hal_bt_extra_beacon_set_data(packet, len)) {
            FURI_LOG_E(TAG, "set_data failed");
        }
        if(!furi_hal_bt_extra_beacon_start()) {
            FURI_LOG_E(TAG, "start failed");
        }

        furi_thread_flags_wait(1, FuriFlagWaitAny, iv);

        furi_hal_bt_extra_beacon_stop();

        furi_mutex_acquire(app->mutex, FuriWaitForever);
        app->sent++;
        furi_mutex_release(app->mutex);
    }

    return 0;
}

/* ---------- input ---------- */

static void start_spam(SpamApp* app) {
    if(app->running) return;
    app->sent = 0;
    app->start_tick = furi_get_tick();
    app->running = true;
    notification_message(app->notification, &sequence_display_backlight_enforce_on);
    notification_message(app->notification, &sequence_blink_start_cyan);
    furi_thread_start(app->thread);
}

static void stop_spam(SpamApp* app) {
    if(!app->running) return;
    app->running = false;
    furi_thread_flags_set(furi_thread_get_id(app->thread), 1);
    furi_thread_join(app->thread);
    notification_message(app->notification, &sequence_blink_stop);
    notification_message(app->notification, &sequence_display_backlight_enforce_auto);
}

static void input_callback(InputEvent* event, void* ctx) {
    SpamApp* app = ctx;
    if(event->type != InputTypeShort && event->type != InputTypeRepeat) return;

    furi_mutex_acquire(app->mutex, FuriWaitForever);

    switch(event->key) {
    case InputKeyOk:
        if(event->type == InputTypeShort) {
            if(app->running) {
                furi_mutex_release(app->mutex);
                stop_spam(app);
                view_port_update(app->view_port);
                return;
            } else {
                start_spam(app);
            }
        }
        break;
    case InputKeyLeft:
    case InputKeyRight: {
        bool was_running = app->running;
        if(was_running) {
            furi_mutex_release(app->mutex);
            stop_spam(app);
            furi_mutex_acquire(app->mutex, FuriWaitForever);
        }
        if(event->key == InputKeyRight) {
            app->mode = (app->mode + 1) % payload_mode_count();
        } else {
            app->mode =
                (app->mode + payload_mode_count() - 1) % payload_mode_count();
        }
        break;
    }
    case InputKeyUp:
        app->power = (app->power + 1) % POWER_COUNT;
        break;
    case InputKeyDown:
        app->power = (app->power + POWER_COUNT - 1) % POWER_COUNT;
        break;
    case InputKeyBack:
        furi_mutex_release(app->mutex);
        return;
    default:
        break;
    }

    furi_mutex_release(app->mutex);
    view_port_update(app->view_port);
}

static void anim_timer_callback(void* ctx) {
    SpamApp* app = ctx;
    app->phase = (app->phase + 1) % 60;
    view_port_update(app->view_port);
}

/* ---------- entry ---------- */

int32_t bt_mega_spam_app(void* p) {
    UNUSED(p);

    GapExtraBeaconConfig prev_cfg;
    const GapExtraBeaconConfig* prev_ptr = furi_hal_bt_extra_beacon_get_config();
    if(prev_ptr) memcpy(&prev_cfg, prev_ptr, sizeof(prev_cfg));
    uint8_t prev_data[EXTRA_BEACON_MAX_DATA_SIZE];
    uint8_t prev_len = furi_hal_bt_extra_beacon_get_data(prev_data);
    bool prev_active = furi_hal_bt_extra_beacon_is_active();

    SpamApp* app = malloc(sizeof(SpamApp));
    memset(app, 0, sizeof(SpamApp));
    app->mutex = furi_mutex_alloc(FuriMutexTypeNormal);

    app->bt = furi_record_open(RECORD_BT);
    bt_disconnect(app->bt);
    furi_hal_bt_ensure_c2_mode(BleGlueC2ModeStack);

    app->base_config.adv_channel_map = GapAdvChannelMapAll;
    app->base_config.adv_power_level = GapAdvPowerLevel_6dBm;
    app->base_config.address_type = GapAddressTypeRandom;
    app->base_config.min_adv_interval_ms = 20;
    app->base_config.max_adv_interval_ms = 30;
    furi_hal_random_fill_buf(app->base_config.address, 6);

    app->power = 0;    /* MAX */
    app->interval = 0; /* 20 ms */
    app->mode = 1;     /* AirPods Pro */

    app->notification = furi_record_open(RECORD_NOTIFICATION);

    app->thread = furi_thread_alloc_ex("BtMegaSpam", 2048, spam_thread, app);

    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, draw_callback, app);
    view_port_input_callback_set(app->view_port, input_callback, app);

    app->gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(app->gui, app->view_port, GuiLayerFullscreen);

    app->anim_timer = furi_timer_alloc(anim_timer_callback, FuriTimerTypePeriodic, app);
    furi_timer_start(app->anim_timer, 100);

    while(!app->exiting) {
        furi_delay_ms(100);
    }

    furi_timer_stop(app->anim_timer);
    furi_timer_free(app->anim_timer);

    stop_spam(app);

    gui_remove_view_port(app->gui, app->view_port);
    view_port_free(app->view_port);
    furi_record_close(RECORD_GUI);
    furi_record_close(RECORD_NOTIFICATION);

    furi_thread_free(app->thread);

    if(furi_hal_bt_extra_beacon_is_active()) furi_hal_bt_extra_beacon_stop();
    if(prev_ptr) furi_hal_bt_extra_beacon_set_config(&prev_cfg);
    furi_hal_bt_extra_beacon_set_data(prev_data, prev_len);
    if(prev_active) furi_hal_bt_extra_beacon_start();

    furi_record_close(RECORD_BT);
    furi_mutex_free(app->mutex);
    free(app);
    return 0;
}