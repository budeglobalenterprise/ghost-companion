// Ghost Companion. Local voice and motion, optional provisioned profile sync and conversations.
#include "link.h"
#include "cloud.h"
#include <atomic>
#include <cmath>
#include "hal/usb_serial_jtag_ll.h"
#include <sys/time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "bsp/esp-bsp.h"
#include "bsp/touch.h"
#include "aht30.h"
#include "driver/i2s_std.h"
#include "driver/i2s_tdm.h"
#include "es7210_adc.h"
#include "es8311_codec.h"
#include "esp_aec.h"
#include "esp_codec_dev_defaults.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_mn_iface.h"
#include "esp_opus_dec.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "icm42670.h"
#include "model_path.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "brain.h"
#include "config.h"
#include "moments.h"
#include "motion.h"
#include "settings.h"
#include "sound.h"
#include "talk.h"

static const char *TAG = "ghost";
static uint32_t ms() { return esp_timer_get_time() / 1000; }

// Shared between the tasks
static QueueHandle_t events;                       // what happened: Heard, from touch, motion and the ears
static std::atomic<int> gMood{CALM}, gMouth{0}, gMic{-1};
static std::atomic<uint32_t> gHopAt{0}, gVolumeAt{0};
static std::atomic<int> gLine{0}, gSaid{0};         // goes up with every line; how much of it is out, 0 .. 100
static std::atomic<int> gSub{-1};                  // which of gSubs is on screen
static std::atomic<bool> gHers{false}, gMenu{false}, gAway{false}, gCard{false};       // gCard: the helpline numbers
static std::atomic<float> gTiltX{0}, gTiltY{0}, gVoiceX{0}, gFingerX{0}, gFingerY{0};
static std::atomic<bool> gFinger{false}, gTalking{false}, gQuiet{false}, gSleep{false};   // gQuiet: nothing going on
static std::atomic<uint32_t> gTouchedAt{0};
static std::atomic<bool> gVoice{false}, gBars{false};                     // she is talking; show the green bars
static std::atomic<int> gBreath{-1}, gBreathMs{1000};                     // breathing: -1 off, 0 let it out, 1 fill up; how long that takes
static std::atomic<const char *> gLeft{nullptr}, gRight{nullptr};         // the two buttons: labels, and what they say
static std::atomic<const char *> gLeftSays{nullptr}, gRightSays{nullptr};
static std::atomic<int> gPicked{-1};               // section picked on a page, or END_SESSION
constexpr int END_SESSION = -2, START_TALK = -3, START_COPY = -4;
static std::atomic<uint32_t> gFocusFrom{0}, gFocusMs{0};                  // the focus session, gFocusMs 0: none
static char gSubs[2][256];
static std::atomic<bool> gOpen{false}, gFree{false};                      // a conversation is open; and whole sentences may go to the server
static std::atomic<int> gTalk{0};                  // FaceState::talk
static std::vector<int16_t> gClip;                 // what she said: the ears fill it while gClipReady is false, the talk task empties it
static std::atomic<bool> gClipReady{false};
static std::atomic<bool> gCopy{false};             // "copy me": the open conversation only says back what she says
static std::atomic<bool> gDock{false};             // for the cloud, see sense.h
static std::atomic<float> gAirC{0}, gAirRh{0}, gNoise{0};
static std::atomic<unsigned> gTouches{0}, gMoves{0};

static Pages shared;                               // only through pages() and set()
static RoomReadings liveReadings;
static portMUX_TYPE sharedLock = portMUX_INITIALIZER_UNLOCKED;
static Pages pages() { taskENTER_CRITICAL(&sharedLock); Pages p = shared; taskEXIT_CRITICAL(&sharedLock); return p; }
static Settings settings() { taskENTER_CRITICAL(&sharedLock); Settings s = shared.s; taskEXIT_CRITICAL(&sharedLock); return s; }
static void set(const Pages &p) { taskENTER_CRITICAL(&sharedLock); shared = p; taskEXIT_CRITICAL(&sharedLock); }
static void setSettings(const Settings &s) { taskENTER_CRITICAL(&sharedLock); shared.s = s; taskEXIT_CRITICAL(&sharedLock); }
static Habits habits() { taskENTER_CRITICAL(&sharedLock); Habits h = shared.habits; taskEXIT_CRITICAL(&sharedLock); return h; }
static void addDrift() { taskENTER_CRITICAL(&sharedLock); shared.habits.drift(); taskEXIT_CRITICAL(&sharedLock); }
static void addFocus(int minutes, uint32_t day) { taskENTER_CRITICAL(&sharedLock); shared.habits.add(minutes, day); taskEXIT_CRITICAL(&sharedLock); }
static Room room() { taskENTER_CRITICAL(&sharedLock); Room r = shared.room; taskEXIT_CRITICAL(&sharedLock); return r; }
static void setRoom(const Room &r) { taskENTER_CRITICAL(&sharedLock); shared.room = r; taskEXIT_CRITICAL(&sharedLock); }
static void setDay(const Day &d) { taskENTER_CRITICAL(&sharedLock); shared.day = d; taskEXIT_CRITICAL(&sharedLock); }

static int focusLeft() {                           // seconds, 0: no session
    const uint32_t gone = ms() - gFocusFrom, all = gFocusMs;
    return gone < all ? int((all - gone + 999) / 1000) : 0;
}
static void showFocus(Pages &p) { p.focusLeft = focusLeft(); p.focusLength = gFocusMs / 60000; }

// USB time is for the local UI only. Never let it set the clock used for TLS.
static std::atomic<uint32_t> usbEpoch{0};
static uint32_t uptimeSeconds() { return esp_timer_get_time() / 1000000; }
static Clock wall() {
    timeval t = {};
    gettimeofday(&t, nullptr);
    if (networkTime()) t.tv_sec += utcOffsetMinutes() * 60;
    else if (const auto base = usbEpoch.load()) t.tv_sec = base + uptimeSeconds();
    Clock c;
    c.set = t.tv_sec >= time_t(FIRST_DAY) * 86400;
    taskENTER_CRITICAL(&sharedLock); const uint32_t last = shared.day.day; taskEXIT_CRITICAL(&sharedLock);
    c.day = c.set ? t.tv_sec / 86400 : last;
    c.minute = c.set ? t.tv_sec % 86400 / 60 : 0;
    return c;
}
static void setWall(uint32_t day, int minute) {
    if (networkTime()) return; // TLS uses the unmodified UTC clock.
    usbEpoch = 0;
    const timeval t = {.tv_sec = time_t(day) * 86400 + minute * 60, .tv_usec = 0};
    settimeofday(&t, nullptr);
}

static void subtitle(const char *text, bool hers) {
    if (!text || settings().film == PLAIN) { gSub = -1; return; }
    const int next = gSub == 0 ? 1 : 0;            // the face may still be reading the other one
    strlcpy(gSubs[next], text, sizeof gSubs[next]);
    gSaid = 0; gHers = hers; gSub = next;
}

// ------------------------------------------------------------------ face
static void faceTask(void *arg) {
    auto panel = static_cast<esp_lcd_panel_handle_t>(arg);
    constexpr int H = 20;  // two smaller DMA buffers free 25 KiB of internal RAM for Wi-Fi
    uint16_t *strip[2];
    for (auto &b : strip) {
        b = static_cast<uint16_t *>(heap_caps_malloc(SCREEN_W * H * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
        assert(b);
    }
    FaceState s;
    int frames = 0, shot = 0, line = 0;
    uint32_t last = ms(), blinkAt = last + 2000, lookAt = last, countAt = last, actAt = last + 9000;
    int act = 0;                                   // what it does to amuse itself
    float lookX = 0, lookY = 0;
    int n = 0;
    esp_task_wdt_add(nullptr);
    while (true) {
        esp_task_wdt_reset();
        uint32_t now = ms();
        float dt = std::min<uint32_t>(now - last, 100) / 1000.f;
        last = now;
        s.t = std::fmod(s.t + dt, 3600.f);
        const bool sleep = gSleep, bored = gQuiet && !sleep;
        s.sleep = std::clamp(s.sleep + (sleep ? dt * .7f : -dt * 5), 0.f, 1.f);
        const float acting = bored && now >= actAt ? (now - actAt) / 1000.f : -1;      // seconds into the act
        if (!bored) actAt = now + 6000 + esp_random() % 9000;
        else if (acting > 3) { actAt = now + 7000 + esp_random() % 18000; act = esp_random() % 4; if (act == 3) shot++; }
        const float yawn = acting >= 0 && acting < 2.4f && act == 0 ? std::sin(acting / 2.4f * 3.14f) : 0;
        Mood mood = Mood(gMood.load());
        if (sleep) mood = CALM;
        if (acting >= 0 && act == 1) mood = HAPPY;                      // a smile at nothing in particular
        if (s.mood != mood) { s.mood = mood; blinkAt = now; }           // a blink hides the change
        s.mouth += (std::max(gMouth / 100.f, sleep ? .06f + .05f * std::sin(s.t * 1.6f) : yawn) - s.mouth) * .6f;
        s.mic = gMic / 100.f;
        if (gMic < 0) s.mic = -1;
        s.volume = gVolumeAt && now - gVolumeAt < 1200 ? settings().volume : -1;
        s.hop = gHopAt && now - gHopAt < 450 ? 1 - (now - gHopAt) / 450.f : 0;
        const int breath = gBreath;
        if (breath < 0) s.breath = -1;
        else s.breath = std::clamp(std::max(s.breath, 0.f) + (breath ? dt : -dt) * 1000 / gBreathMs, 0.f, 1.f);

        if (now > blinkAt + 160) blinkAt = now + 1800 + esp_random() % 3500;
        s.blink = now >= blinkAt ? 1 - std::fabs((now - blinkAt) / 80.f - 1) : 0;
        s.blink = std::max({s.blink, std::min(1.f, yawn * 1.2f), s.sleep, breath >= 0 ? 1.f : 0.f});
        if (acting >= 0 && act == 2) { lookX = .8f; lookY = -.8f; lookAt = now + 300; }      // looks at the moon
        if (now > lookAt) {
            lookAt = now + 700 + esp_random() % 2200;
            lookX = esp_random() % 3 ? 0 : (int(esp_random() % 200) - 100) / 100.f;     // mostly at her
            lookY = esp_random() % 3 ? 0 : (int(esp_random() % 160) - 80) / 100.f;
        }
        if (gVoiceX != 0) lookX = gVoiceX;                 // towards her voice
        if (gFinger) { lookX = gFingerX; lookY = gFingerY; lookAt = now + 600; }
        s.tiltX += (gTiltX - s.tiltX) * .25f;
        s.tiltY += (gTiltY - s.tiltY) * .25f;
        s.lookX += (lookX - s.lookX) * .3f;
        s.lookY += (lookY - s.lookY) * .3f;

        s.iris = std::min(1.f, s.iris + dt * .8f);
        if (line != gLine) { line = gLine; shot += 1 + esp_random() % 3; }
        direct(s, dt, shot);
        const int sub = gSub;
        s.sub = sub >= 0 ? gSubs[sub] : nullptr;
        s.subAt = gSaid / 100.f;
        s.hers = gHers;

        s.left = gLeft; s.right = gRight;
        s.card = gCard;
        s.talk = gTalk;

        const bool menu = gMenu;
        const Clock clock = wall();
        s.minute = clock.set ? clock.minute : -1;
        Pages page = pages();
        showFocus(page);
        page.t = s.t;
        if (menu) {
            page.link = Talk::link();
            taskENTER_CRITICAL(&sharedLock);
            page.readings = liveReadings;
            taskEXIT_CRITICAL(&sharedLock);
        }
        s.focus = page.focusLeft && !s.card ? std::min(1.f, page.focusLeft / (page.focusLength * 60.f)) : -1;
        s.focusLeft = page.focusLeft; s.drifts = page.habits.drifts;
        int at;
        const int next = page.day.next(clock, at);
        s.upcoming[0] = 0;
        if (next >= 0) snprintf(s.upcoming, sizeof s.upcoming, "%.11s %02d:%02d",
                                page.day.task[next].name, at / 60 % 24, at % 60);
        frames++;
        if (now - countAt > 20000) { ESP_LOGI(TAG, "%.1f pictures a second", frames * 1000.f / (now - countAt)); frames = 0; countAt = now; }
        for (int y = 0; y < SCREEN_H; y += H, n ^= 1) {
            if (menu) drawMenu(page, strip[n], y, H); else drawFace(s, strip[n], y, H);
            // Each call first waits for the previous strip to leave, so the other buffer is free to draw in.
            esp_lcd_panel_draw_bitmap(panel, 0, y, SCREEN_W, y + H, strip[n]);
        }
        if (frames % 4 == 0) vTaskDelay(1);        // let the quieter tasks have a turn
    }
}

// ------------------------------------------------------------------ touch and motion
static Pack pack;
static void send(Trigger t, int cat = -1) {
    gHopAt = ms();
    const Heard h = {t, int16_t(cat)};
    xQueueSend(events, &h, 0);
}

static void saveBlob(const char *name, const void *data, size_t n) {
    nvs_handle_t h;
    if (nvs_open("ghostbuddy", NVS_READWRITE, &h) != ESP_OK) return;
    esp_err_t e = nvs_set_blob(h, name, data, n);
    if (e == ESP_OK) e = nvs_commit(h);
    if (e != ESP_OK) ESP_LOGW(TAG, "could not save %s: %s", name, esp_err_to_name(e));
    nvs_close(h);
}
template <class T> static bool loadBlob(nvs_handle_t h, const char *name, T &to) {
    T t;
    size_t n = sizeof t;
    if (nvs_get_blob(h, name, &t, &n) != ESP_OK || n != sizeof t) return false;
    to = t;
    return true;
}
static bool load() {
    esp_err_t e = nvs_flash_init();
    if (e != ESP_OK) ESP_LOGE(TAG, "Settings unavailable. Preserve NVS for recovery: %s", esp_err_to_name(e));
    Pages p;
    nvs_handle_t h;
    bool initRoutine = e == ESP_OK;
    if (nvs_open("ghostbuddy", NVS_READONLY, &h) == ESP_OK) {
        loadBlob(h, "settings", p.s);
        loadBlob(h, "habits", p.habits);
        loadBlob(h, "room", p.room);
        if (loadBlob(h, "day", p.day)) initRoutine = p.day.version == 1;
        else loadBlob(h, "day", static_cast<SavedDayV1 &>(p.day));
        nvs_close(h);
    }
    p.s.clean();
    p.habits.clean();
    p.room.clean();
    p.s.volume = 0;  // Start silent even with old NVS settings. Volume is adjustable after boot.
    set(p);
    return initRoutine;
}
static void saveMemory(Director &d) {
    saveBlob("memory", &d.memory, sizeof d.memory);
    saveBlob("used", d.used.data(), d.used.size() * 2);
}
static void loadMemory(Director &d) {
    nvs_handle_t h;
    if (nvs_open("ghostbuddy", NVS_READONLY, &h) != ESP_OK) return;
    Memory m;
    std::vector<uint16_t> used;
    size_t bytes = 0;
    if (loadBlob(h, "memory", m)) {
          if (nvs_get_blob(h, "used", nullptr, &bytes) == ESP_OK && bytes == d.used.size()*sizeof(uint16_t)) {
              used.resize(d.used.size());
              if (nvs_get_blob(h, "used", used.data(), &bytes) != ESP_OK) used.clear();
          }
        d.recall(m, used);
    }
    nvs_close(h);
}

// The SENSOR dock: temperature, and a radar that sees people move. Pins from Espressif's esp-box repository.
static void dockTask(void *) {
    i2c_master_bus_handle_t bus = nullptr;
    aht30_handle_t air = nullptr;
    float c = 0, rh = 0;
    if (i2c_master_get_bus_handle(BSP_I2C_NUM == 1 ? 0 : 1, &bus) != ESP_OK) {
        vTaskDelete(nullptr); return;
    }
    const bool dock = i2c_master_probe(bus, AHT30_I2C_ADDRESS, 100) == ESP_OK &&
        aht30_create(bus, AHT30_I2C_ADDRESS, &air) == ESP_OK;
    i2c_master_dev_handle_t light = nullptr;
    if (USE_BH1750 && i2c_master_probe(bus, 0x23, 50) == ESP_OK) {
        i2c_device_config_t cfg = {};
        cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        cfg.device_address = 0x23;
        cfg.scl_speed_hz = 100000;
        if (i2c_master_bus_add_device(bus, &cfg, &light) != ESP_OK) light = nullptr;
    }
    if (!dock && !light) { vTaskDelete(nullptr); return; }
    constexpr gpio_num_t RADAR = GPIO_NUM_21;
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << RADAR;
    io.mode = GPIO_MODE_INPUT;
    const bool radar = dock && gpio_config(&io) == ESP_OK;
    uint32_t seen = ms(), airAt = 0, saidAt = 0;
    RoomReadings sample;
    uint32_t lightAt = ms() - 2000;
    bool measuring = false;
    while (true) {
        const uint32_t now = ms();
        if (light && !measuring && now - lightAt >= 2000) {
            lightAt = now;
            const uint8_t start = 0x20; // BH1750 one-time high resolution
            measuring = i2c_master_transmit(light, &start, 1, 50) == ESP_OK;
            if (!measuring) sample.lux = -1;
        } else if (measuring && now - lightAt >= 200) {
            uint8_t bytes[2];
            sample.lux = i2c_master_receive(light, bytes, 2, 50) == ESP_OK ?
                RoomReadings::toLux(bytes[0], bytes[1]) : -1;
            measuring = false;
        }
        if (radar && gpio_get_level(RADAR)) {
            seen = now;
            sample.present = 1;
            if (gAway) { gAway = false; send(Trigger::ARRIVE); }
        } else if (radar && !gAway && now - seen > AWAY_S * 1000) {
            sample.present = 0;
            send(Trigger::LEAVE); vTaskDelay(pdMS_TO_TICKS(200)); gAway = true;
        }
        if (dock && (!airAt || now - airAt > 60000)) {
            airAt = now;
            const bool ok = aht30_get_temperature_humidity_value(air, &c, &rh) == ESP_OK;
            if (!sample.readAir(ok, c, rh)) {
                gDock = false;
            } else {
                c -= DOCK_WARMER_C;
                gAirC = c; gAirRh = rh; gDock = true;
                ESP_LOGI(TAG, "room %.1f C, %.0f %%, somebody here: %d", c, rh, !gAway);
                if ((c > HOT_C || c < COLD_C) && !gAway && now > 60000 && (!saidAt || now - saidAt > 30 * 60000)) {
                    saidAt = now;
                    send(c > HOT_C ? Trigger::HOT : Trigger::COLD);
                }
            }
        }
        taskENTER_CRITICAL(&sharedLock);
        liveReadings = sample;
        taskEXIT_CRITICAL(&sharedLock);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static void inputTask(void *) {
    esp_lcd_touch_handle_t touch = nullptr;
    if (bsp_touch_new(nullptr, &touch) != ESP_OK) { touch = nullptr; ESP_LOGW(TAG, "no touch screen found"); }

    icm42670_handle_t imu = nullptr;
    const icm42670_cfg_t imuCfg = {ACCE_FS_4G, ACCE_ODR_100HZ, GYRO_FS_500DPS, GYRO_ODR_100HZ};
    if (icm42670_create(bsp_i2c_get_handle(), ICM42670_I2C_ADDRESS, &imu) != ESP_OK || icm42670_config(imu, &imuCfg) != ESP_OK ||
        icm42670_acce_set_pwr(imu, ACCE_PWR_LOWNOISE) != ESP_OK || icm42670_gyro_set_pwr(imu, GYRO_PWR_LOWNOISE) != ESP_OK) {
        imu = nullptr;
        ESP_LOGW(TAG, "no motion sensor found, shaking does nothing");
    }
    xTaskCreatePinnedToCore(dockTask, "dock", 4096, nullptr, 2, nullptr, 0);       // the touch screen has started the I2C buses

    // The mute button on top holds its state on this pin; the BOOT button opens the settings too.
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << BSP_BUTTON_MUTE_IO | 1ULL << BSP_BUTTON_CONFIG_IO;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&io);
    int mute = gpio_get_level(BSP_BUTTON_MUTE_IO), muteFor = 0;
    ESP_LOGI(TAG, "mute pin %d", mute);

    Motion motion;
    Pages page = pages();
    Settings &set_ = page.s, saved = set_;
    bool down = false, used = false, wasHome = true, menuFinger = false;
    int x0 = 0, y0 = 0, x = 0, y = 0, vol0 = 0, away = 0, strokes = 0, turnX = 0, dir = 0;
    uint32_t downAt = 0, menuAt = 0, logAt = ms();
    UsbTime timeInput;
    float most = 0, mostTurn = 0;
    const auto openMenu = [&](bool open, Tab tab = HOME) {
        used = true;                               // this touch is not a tap any more
        if (open == gMenu) return;
        menuAt = ms(); menuFinger = false;
        if (open) {
            gMenu = true;                          // the talking stops first
            vTaskDelay(pdMS_TO_TICKS(60));
            page = pages(); page.clock = wall(); page.moved = false;
            set(page);
            menuOpen(tab);
            return;
        }
        if (page.moved) {
            setWall(page.clock.day, page.clock.minute);
            page.day.day = page.clock.day; page.day.clockMoved(); page.moved = false;
            ESP_LOGI(TAG, "clock set to %02d:%02d", page.clock.minute / 60, page.clock.minute % 60);
        }
        set(page);
        if (memcmp(&saved, &set_, sizeof saved)) { saved = set_; saveBlob("settings", &saved, sizeof saved); }
        saveBlob("habits", &page.habits, sizeof page.habits);
        saveBlob("room", &page.room, sizeof page.room);
        saveBlob("day", &page.day, sizeof page.day);                       // the flash skips what has not changed
        gMenu = false;
    };
    esp_task_wdt_add(nullptr);
    while (true) {
        esp_task_wdt_reset();
        uint32_t now = ms();
        // Our secondary console uses driverless USB Serial/JTAG. IDF 5.5's
        // nonblocking VFS read only counts bytes buffered by the optional ISR.
        if (!networkTime() && !usbEpoch && uptimeSeconds() < 60) {
            uint8_t data[32];
            const int n = usb_serial_jtag_ll_read_rxfifo(data, sizeof data);
            for (int i = 0; i < n; ++i) {
                const uint32_t local = timeInput.feed(data[i]);
                if (local && !networkTime()) {
                    usbEpoch = local - uptimeSeconds();
                    ESP_LOGI(TAG, "clock ready (USB)");
                }
            }
        }
        bool home = !gpio_get_level(BSP_BUTTON_CONFIG_IO);
        if (touch) {
            esp_lcd_touch_point_data_t p[1] = {};
            uint8_t count = 0, circle = 0;
            if (esp_lcd_touch_read_data(touch) == ESP_OK) {
                esp_lcd_touch_get_data(touch, p, &count, 1);
                if (esp_lcd_touch_get_button_state(touch, 0, &circle) == ESP_OK && circle) home = true;
            }
            away = count ? 0 : away + 1;           // one empty reading is not a lifted finger
            if (count) { x = p[0].x; y = p[0].y; }
            if (count && !down) gTouches++;
            if (gMenu) {
                if (count) {
                    // The finger that opened the page has to lift before it can press anything on it.
                    if (!down || menuFinger) {
                        const int light = set_.light;
                        if (!page.moved) page.clock = wall();
                        showFocus(page);
                        const MenuHit hit = menuTouch(page, x, y, !down);
                        menuFinger = true;
                        if (hit == MenuHit::CHANGED) set(page);
                        if (set_.light != light) bsp_display_brightness_set(set_.light);
                        if (hit == MenuHit::SAY) gPicked = pack.cat(menuSays());
                        if (hit == MenuHit::END_FOCUS) gPicked = END_SESSION;
                        if (hit == MenuHit::LISTEN) gPicked = START_TALK;
                        if (hit == MenuHit::COPY) gPicked = START_COPY;
                        if (hit == MenuHit::CLOSE || hit == MenuHit::LISTEN || hit == MenuHit::COPY || hit == MenuHit::SAY || hit == MenuHit::END_FOCUS) openMenu(false);
                    }
                    down = true; used = true; menuAt = now;
                } else if (away >= 3) { down = false; menuFinger = false; }
                if (gMenu && !page.moved && wall().minute != page.clock.minute) { page.clock = wall(); set(page); }
                if (now - menuAt > menuIdleMs()) openMenu(false);
            } else if (count && !down) {
                down = true; used = false; x0 = turnX = x; y0 = y; downAt = now; vol0 = set_.volume; strokes = dir = 0;
            } else if (count) {
                const int side = x > turnX + 25 ? 1 : x < turnX - 25 ? -1 : 0;     // stroking: 25 pixels one way, then on
                if (side) { strokes += side != dir || std::abs(x - x0) > 90; dir = side; turnX = x; }
                const bool level = std::abs(y - y0) < 45;
                if (!used && strokes >= 2 && level) { used = true; send(Trigger::STROKE); }
                else if (!strokes && (std::abs(y - y0) > 30 || (used && gVolumeAt && now - gVolumeAt < 300))) {      // slide = volume
                    set_.volume = std::clamp(vol0 + (y0 - y) / 2, 0, 100);
                    setSettings(set_);
                    gVolumeAt = now;
                    used = true;
                } else if (!used && !strokes && now - downAt > 900) openMenu(true);
            } else if (down && away >= 3) {
                down = false;
                if (memcmp(&saved, &set_, sizeof saved)) { saved = set_; saveBlob("settings", &saved, sizeof saved); }
                const char *const button = y0 < BUTTONS_Y || gSub >= 0 ? nullptr : x0 < SCREEN_W / 2 ? gLeftSays.load() : gRightSays.load();
                if (used || strokes) {}
                else if (gCard) { if (y0 >= BUTTONS_Y) send(Trigger::PHRASE, pack.cat("say.okay")); else send(Trigger::POKE); }
                else if (button) send(Trigger::PHRASE, pack.cat(button));
                else if (y0 > BUTTONS_Y - 3 && gSub < 0) {                 // the lines, or the time
                    if (focusLeft() && x0 >= DRIFT_X) addDrift();
                    else openMenu(true, focusLeft() ? FOCUS : x0 < 90 ? HOME : MY_DAY);
                }
                else send(Trigger::POKE);
            }
            gFinger = down && !gMenu;
            if (down) gTouchedAt = now;
            gFingerX = std::clamp((x - SCREEN_W / 2) / 110.f, -1.f, 1.f);
            gFingerY = std::clamp((y - 100) / 80.f, -1.f, 1.f);
        }
        if (!gMenu && !down && !gSleep) {
            const int requested=Cloud::takeLight();
            if (requested>=10 && requested<=100 && requested!=set_.light) {
                set_.light=uint8_t(requested);
                setSettings(set_);
                bsp_display_brightness_set(set_.light);
            }
            if (const int v=Cloud::takeVolume(); v>=0 && v<=100 && v!=set_.volume) {
                set_.volume=uint8_t(v);
                setSettings(set_);
                gVolumeAt = now;                   // shows the level, as a slide does
            }
        }
        Cloud::reportLight(set_.light);
        for (struct { Thing t; int v; } c; Cloud::takeRoom(c.t, c.v);) {       // switched on the dashboard
            if (gMenu) { page.room.apply(c.t, c.v); set(page); }
            else { Room r = room(); r.apply(c.t, c.v); setRoom(r); }
        }
        Cloud::reportRoom(room());
        Sense felt;
        felt.dock = gDock; felt.here = !gAway; felt.c = gAirC; felt.rh = gAirRh;
        felt.noise = decibels(gNoise); felt.volume = set_.volume; felt.touches = gTouches; felt.moves = gMoves;
        if (const Clock c = wall(); c.set) {
            taskENTER_CRITICAL(&sharedLock);
            felt.dated = true; felt.glasses = shared.day.glasses(c.day); felt.focus = shared.habits.today(c.day); felt.streak = shared.habits.days();
            taskEXIT_CRITICAL(&sharedLock);
        }
        Cloud::reportSense(felt);
        if (home && !wasHome) openMenu(!gMenu);
        wasHome = home;

        const int m = gpio_get_level(BSP_BUTTON_MUTE_IO);
        muteFor = m != mute ? muteFor + 1 : 0;
        if (muteFor > 3) { mute = m; muteFor = 0; ESP_LOGI(TAG, "mute pin %d", m); send(m ? Trigger::UNMUTED : Trigger::MUTED); }

        icm42670_value_t a, w;
        if (imu && icm42670_get_acce_value(imu, &a) == ESP_OK && icm42670_get_gyro_value(imu, &w) == ESP_OK) {
            const float acc[3] = {a.x, a.y, a.z}, gyr[3] = {w.x, w.y, w.z};
            const Trigger t = motion.feed(acc, gyr, now);
            gTiltX = motion.tiltX * TILT_SIDE; gTiltY = motion.tiltY;
            most = std::max(most, motion.jolt); mostTurn = std::max(mostTurn, motion.turn);
            if (t != Trigger::QUIET && !gMenu) {
                // A tap on the screen shakes the box too, and small things are not worth breaking off a sentence for.
                const bool small = t == Trigger::KNOCK || t == Trigger::PUTDOWN || t == Trigger::CARRY || t == Trigger::LYING || t == Trigger::CROOKED;
                const bool skip = (small && (gTalking || gOpen)) || (t == Trigger::KNOCK && gTouchedAt && now - gTouchedAt < 900);
                ESP_LOGI(TAG, "motion %d%s", int(t), skip ? " (skipped)" : "");
                if (!skip) { gMoves++; send(t); }
            }
            if (now - logAt > 20000) {
                logAt = now;
                ESP_LOGI(TAG, "motion: g %.2f %.2f %.2f, most jolt %.3f g, most turn %.1f deg/s", a.x, a.y, a.z, most, mostTurn);
                most = mostTurn = 0;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

// ------------------------------------------------------------------ voice and ears
static const esp_partition_t *voices;
static esp_codec_dev_handle_t speaker, mic;

static bool readPack(uint32_t pos, void *to, uint32_t n) { return esp_partition_read(voices, pos, to, n) == ESP_OK; }

static int level(const int16_t *x, int n) {
    float sum = 0;
    for (int i = 0; i < n; i++) sum += float(x[i]) * x[i];
    return int(std::sqrt(sum / n));
}

static bool interrupted() { return gMenu || uxQueueMessagesWaiting(events); }

// The BSP only opens two microphones. The third input of the mic chip hears what goes to the speaker, and that is what
// takes the box's own voice out of the recording. Slots as they arrive: mic 1, speaker, mic 2, nothing.
static void openSound() {
    i2s_chan_handle_t tx = nullptr, rx = nullptr;
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.auto_clear = true;
    ESP_ERROR_CHECK(i2s_new_channel(&chan, &tx, &rx));
    i2s_std_config_t out = {.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(16000),
                            .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO), .gpio_cfg = {}};
    out.gpio_cfg.mclk = BSP_I2S_MCLK; out.gpio_cfg.bclk = BSP_I2S_SCLK; out.gpio_cfg.ws = BSP_I2S_LCLK;
    out.gpio_cfg.dout = BSP_I2S_DOUT; out.gpio_cfg.din = GPIO_NUM_NC;
    i2s_tdm_config_t in = {.clk_cfg = I2S_TDM_CLK_DEFAULT_CONFIG(16000),
                           .slot_cfg = I2S_TDM_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO,
                                                                        i2s_tdm_slot_mask_t(I2S_TDM_SLOT0 | I2S_TDM_SLOT1 | I2S_TDM_SLOT2 | I2S_TDM_SLOT3)), .gpio_cfg = {}};
    in.gpio_cfg.mclk = BSP_I2S_MCLK; in.gpio_cfg.bclk = BSP_I2S_SCLK; in.gpio_cfg.ws = BSP_I2S_LCLK;
    in.gpio_cfg.dout = GPIO_NUM_NC; in.gpio_cfg.din = BSP_I2S_DSIN;
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx, &out));
    ESP_ERROR_CHECK(i2s_channel_init_tdm_mode(rx, &in));
    ESP_ERROR_CHECK(i2s_channel_enable(tx));
    ESP_ERROR_CHECK(i2s_channel_enable(rx));
    audio_codec_i2s_cfg_t wires = {};
    wires.port = I2S_NUM_0; wires.rx_handle = rx; wires.tx_handle = tx;
    const audio_codec_data_if_t *data = audio_codec_new_i2s_data(&wires);

    audio_codec_i2c_cfg_t bus = {};
    bus.port = BSP_I2C_NUM; bus.addr = ES8311_CODEC_DEFAULT_ADDR; bus.bus_handle = bsp_i2c_get_handle();
    es8311_codec_cfg_t amp = {};
    amp.ctrl_if = audio_codec_new_i2c_ctrl(&bus);
    amp.gpio_if = audio_codec_new_gpio();
    amp.codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC;
    amp.pa_pin = BSP_POWER_AMP_IO;
    amp.use_mclk = true;
    amp.hw_gain.pa_voltage = 5.0; amp.hw_gain.codec_dac_voltage = 3.3;
    esp_codec_dev_cfg_t dev = {.dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = es8311_codec_new(&amp), .data_if = data};
    speaker = esp_codec_dev_new(&dev);

    bus.addr = ES7210_CODEC_DEFAULT_ADDR;
    es7210_codec_cfg_t adc = {};
    adc.ctrl_if = audio_codec_new_i2c_ctrl(&bus);
    adc.mic_selected = ES7210_SEL_MIC1 | ES7210_SEL_MIC2 | ES7210_SEL_MIC3 | ES7210_SEL_MIC4;
    dev = {.dev_type = ESP_CODEC_DEV_TYPE_IN, .codec_if = es7210_codec_new(&adc), .data_if = data};
    mic = esp_codec_dev_new(&dev);
    assert(speaker && mic);

    esp_codec_dev_sample_info_t fs = {};
    fs.sample_rate = 16000;
    fs.bits_per_sample = 16;
    fs.channel = 1;
    ESP_ERROR_CHECK(esp_codec_dev_open(speaker, &fs));
    fs.channel = 4;
    fs.channel_mask = 15;
    ESP_ERROR_CHECK(esp_codec_dev_open(mic, &fs));
    esp_codec_dev_set_out_vol(speaker, settings().volume);
    esp_codec_dev_set_in_channel_gain(mic, 1 << 0 | 1 << 1, MIC_GAIN_DB);
    esp_codec_dev_set_in_channel_gain(mic, 1 << 2, 0);
}

// Takes a clip apart into 20 ms pieces.
class Voice {
public:
    explicit Voice(const Clip &c) : at(c.pos), left(c.frames) {
        if (!dec) {
            esp_opus_dec_cfg_t cfg = {.sample_rate = 16000, .channel = 1, .frame_duration = ESP_OPUS_DEC_FRAME_DURATION_20_MS, .self_delimited = false, .enable_plc = false};
            if (esp_opus_dec_open(&cfg, sizeof cfg, &dec) != ESP_AUDIO_ERR_OK) { ESP_LOGE(TAG, "no sound decoder"); dec = nullptr; }
        } else esp_opus_dec_reset(dec);
    }
    bool next(int16_t (&pcm)[FRAME]) {
        uint8_t in[256];
        if (!left-- || !dec || !readPack(at, in, sizeof in)) return false;       // reading a little past the clip is fine, see make_voices.py
        esp_audio_dec_in_raw_t raw = {.buffer = in + 1, .len = in[0], .consumed = 0, .frame_recover = ESP_AUDIO_DEC_RECOVERY_NONE};
        esp_audio_dec_out_frame_t frame = {.buffer = reinterpret_cast<uint8_t *>(pcm), .len = sizeof pcm, .needed_size = 0, .decoded_size = 0};
        esp_audio_dec_info_t info = {};
        at += 1 + in[0];
        return esp_opus_dec_decode(dec, &raw, &frame, &info) == ESP_AUDIO_ERR_OK && frame.decoded_size == sizeof pcm;
    }
private:
    uint32_t at, left;
    static inline void *dec = nullptr;
};

static void chime(Chime kind, bool always = false) {
    if (!always && settings().film != FULL) return;
    static int16_t out[512];
    ChimePlayer p(kind);
    esp_codec_dev_set_out_vol(speaker, settings().volume);
    for (int left = p.samples(); left > 0 && !interrupted(); left -= 512) {
        esp_task_wdt_reset();
        p.fill(out, 512);
        esp_codec_dev_write(speaker, out, sizeof out);
    }
}

// Says something: `frames` pieces of 20 ms from next(). Returns false when a touch, a word or a shake cut it short.
template <class Next> static bool speak(uint32_t frames, Mood mood, const char *words, Next next) {
    static int16_t out[FRAME];
    int lag[5] = {}, lagAt = 0;                    // the speaker is about 90 ms behind us, so the mouth waits too
    gMood = mood;
    gLine++;
    if (*words) subtitle(words, false);
    int volume = -1;
    for (uint32_t n = 0; next(out); n++) {
        esp_task_wdt_reset();
        if (interrupted()) { gMouth = 0; if (!gHers) gSub = -1; return false; }
        gSaid = n * 100 / frames;
        if (int v = settings().volume; volume != v) { volume = v; esp_codec_dev_set_out_vol(speaker, volume); }
        gMouth = lag[lagAt];
        lag[lagAt] = std::clamp((level(out, FRAME) - 700) / 90, 0, 100);
        lagAt = (lagAt + 1) % 5;
        esp_codec_dev_write(speaker, out, sizeof out);
    }
    memset(out, 0, sizeof out);
    for (int i = 0; i < 5; i++) { gMouth = lag[(lagAt + i) % 5]; esp_codec_dev_write(speaker, out, sizeof out); }
    gMouth = 0;
    gSub = -1;
    return true;
}

static bool play(int index) {
    if (index < 0) return true;
    const Clip &c = pack.clips[index];
    char words[256] = {};
    uint16_t len = 0;
    if (!readPack(c.text, &len, 2) || len >= sizeof words || !readPack(c.text + 2, words, len)) words[0] = 0;
    Voice voice(c);
    return speak(c.frames, Mood(c.mood), words, [&](int16_t (&pcm)[FRAME]) { return voice.next(pcm); });
}

// Always listening, also while it talks: then only for the few words that may break in.
struct Ears {
    static constexpr int CHUNK = 512;              // 32 ms, what the recogniser wants
    static constexpr int STEP = CHUNK / 16;
    esp_mn_iface_t *net = nullptr;
    model_iface_data_t *model = nullptr;
    aec_handle_t *aec = nullptr;
    int16_t *raw = nullptr, *near = nullptr, *far = nullptr, *clean = nullptr;
    std::vector<bool> bargeIn;                     // by section
    Judge judge;
    Talk::Recorder recorder;
    int deaf = 0, loudAt = 9999;                   // deaf: ms to ignore, its own voice is still in the room

    void begin() {
        srmodel_list_t *models = esp_srmodel_init("model");
        char *name = models ? esp_srmodel_filter(models, ESP_MN_PREFIX, ESP_MN_ENGLISH) : nullptr;
        if (name) net = esp_mn_handle_from_name(name);
        if (net) model = net->create(name, 6000);
        if (model && net->get_samp_chunksize(model) != CHUNK) model = nullptr;
        if (model) {
            esp_mn_commands_alloc(net, model);
            esp_mn_commands_clear();
            for (auto &p : pack.phrases)
                if (esp_mn_commands_add(p.cat + 1, const_cast<char *>(p.text.c_str())) != ESP_OK) ESP_LOGW(TAG, "can't listen for: %s", p.text.c_str());
            esp_mn_commands_update();
        } else ESP_LOGW(TAG, "no speech model: it still reacts to her voice, but not to words");
        judge.always = pack.cat("say.crisis");
        for (auto &c : pack.cats) bargeIn.push_back(c == "say.stop" || c == "say.crisis");
        const auto grab = [](int n) { return static_cast<int16_t *>(heap_caps_aligned_calloc(16, n, 2, MALLOC_CAP_INTERNAL)); };
        raw = grab(CHUNK * 4); near = grab(CHUNK); far = grab(CHUNK); clean = grab(CHUNK);
        assert(raw && near && far && clean);
        aec = aec_create(16000, 4, 1, AEC_MODE_SR_LOW_COST);
        if (!aec || aec->frame_size != CHUNK) { ESP_LOGW(TAG, "no echo cancelling: it can't hear her while it talks"); aec = nullptr; }
    }

    // Sound reaches the nearer mic first. Adds up how well the two match for every small delay.
    static constexpr int LAG = 4;
    float match[2 * LAG + 1] = {};
    void locate() {
        for (int d = -LAG; d <= LAG; d++) {
            float sum = 0;
            for (int i = LAG; i < CHUNK - LAG; i++) sum += float(raw[4 * i]) * raw[4 * (i + d) + 2];
            match[d + LAG] = match[d + LAG] * .8f + sum;
        }
        const int best = std::max_element(match, match + 2 * LAG + 1) - match - LAG;
        gVoiceX = match[best + LAG] > 0 ? std::clamp(best * VOICE_SIDE / 2.f, -1.f, 1.f) : 0;
    }

    // One chunk of sound in, whatever she said out.
    Heard hear(int16_t *x, bool talking) {
        const int l = level(x, CHUNK);
        Heard h;
        if (talking) loudAt = l > VOICE_MIN ? 0 : loudAt + STEP;
        const esp_mn_state_t state = model ? net->detect(model, x) : ESP_MN_STATE_DETECTING;
        if (state == ESP_MN_STATE_TIMEOUT) net->clean(model);
        if (state == ESP_MN_STATE_DETECTED) {
            const esp_mn_results_t *r = net->get_results(model);
            if (r && r->num > 0 && r->command_id[0] > 0 && size_t(r->command_id[0]) <= bargeIn.size()) {
                const int cat = r->command_id[0] - 1;
                snprintf(word, sizeof word, "\"%s\"", r->string);
                if (!talking && needsTap(r->string) && !gOpen) {}
                else if (!talking && gCopy && !bargeIn[cat]) {}          // copied, not obeyed
                else if (!talking) judge.offer(r->string, cat, r->prob[0]);
                else if (bargeIn[cat] && r->prob[0] >= BARGE_SURE && loudAt < 1500) h = {Trigger::PHRASE, int16_t(cat)};
            }
            net->clean(model);
        }
        if (talking) return h;
        int hiss = 0;
        for (int i = 1; i < CHUNK; i++) hiss += (x[i] < 0) != (x[i - 1] < 0);
        const int peak = judge.gate.peak, spoken = judge.gate.spoken;
        const bool record = gOpen && gFree;        // only then is anything kept
        judge.strict = record;
        if (record != recorder.on()) { if (record) recorder.start(); else recorder.stop(); }
        const bool full = recorder.feed(x, CHUNK, spoken > 0);
        h = judge.feed(l, STEP, std::min(1.f, hiss * 2.f / CHUNK));
        gNoise = judge.gate.floor;
        if (full && h.t == Trigger::QUIET) { h.t = Trigger::SPOKE; judge.restart(); }
        if (h.t == Trigger::CLAP && gOpen) h = {};
        if (recorder.on() && !gClipReady && (h.t == Trigger::SPOKE || h.t == Trigger::LOUD || h.t == Trigger::WHISPER || h.t == Trigger::LAUGHED)) {
            gClip = recorder.take();
            gClipReady = true;
        } else if (h.t != Trigger::QUIET) recorder.forget();
        if (h.t != Trigger::QUIET) ESP_LOGI(TAG, "sound %d: voice %d ms, peak %d, room %d, side %.1f", int(h.t), spoken, peak, int(judge.gate.floor), gVoiceX.load());
        gMic = gBars ? std::clamp(l / 40, 0, 100) : -1;
        return h;
    }
    char word[270] = {};

    void run() {
        bool was = false;
        uint32_t busy = 0, logAt = ms();
        float own = 0, left = 0; int n = 0;        // how loud its own voice is before and after the cancelling
        esp_task_wdt_add(nullptr);
        while (true) {
            esp_task_wdt_reset();
            if (esp_codec_dev_read(mic, raw, CHUNK * 8) != ESP_CODEC_DEV_OK) { vTaskDelay(pdMS_TO_TICKS(STEP)); continue; }
            const uint32_t t0 = esp_timer_get_time();
            const bool talking = gTalking;
            for (int i = 0; i < CHUNK; i++) { near[i] = raw[4 * i]; far[i] = raw[4 * i + 1]; }
            if (talking != was) {                  // a clean start each time the turn changes
                was = talking;
                judge.restart(); loudAt = 9999;
                if (!talking) deaf = 250;
                if (model) net->clean(model);
                std::fill(match, match + 2 * LAG + 1, 0.f);
                gVoiceX = 0; gVoice = false; gMic = -1;
            }
            Heard h;
            if (talking) {
                if (aec) {
                    aec_process(aec, near, far, clean);
                    own += level(near, CHUNK); left += level(clean, CHUNK); n++;
                    h = hear(clean, true);
                }
            } else if (deaf > 0) deaf -= STEP;
            else {
                h = hear(near, false);
                gVoice = judge.gate.spoken > 0;
                if (judge.gate.voice) locate();
                if (judge.gate.silence > 1500) gVoiceX = 0;
            }
            if (h.t == Trigger::CLAP && gTouchedAt && ms() - gTouchedAt < 900) h.t = Trigger::QUIET;     // that was the finger
            if (h.t != Trigger::QUIET && !gMenu && gTalking == talking) {
                if (h.t == Trigger::PHRASE) subtitle(word, true);
                xQueueSend(events, &h, 0);
            }
            busy += uint32_t(esp_timer_get_time()) - t0;
            if (ms() - logAt > 20000) {
                ESP_LOGI(TAG, "ears: %d%% of a core, own voice %d, after cancelling %d, free %d kB inside, %d kB outside", int(busy / 10 / (ms() - logAt)), n ? int(own / n) : 0,
                         n ? int(left / n) : 0, int(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), int(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
                busy = 0; own = left = 0; n = 0; logAt = ms();
            }
        }
    }
};

static void earsTask(void *starter) {
    static Ears ears;
    ears.begin();
    xTaskNotifyGive(static_cast<TaskHandle_t>(starter));
    ears.run();
}

// In and out together. Any touch, word or shake ends it.
static bool breathe() {
    bool whole = true;
    for (int i = 0; i < BREATHS * 2 && whole; i++) {
        static std::vector<int> say[2];
        const bool in = i % 2 == 0;
        if (say[in].empty()) for (size_t k = 0; k < pack.clips.size(); k++) if (pack.clips[k].cat == pack.cat(in ? "breath.in" : "breath.out")) say[in].push_back(k);
        const uint32_t from = ms(), last = in ? BREATHE_IN : BREATHE_OUT;
        gBreathMs = last; gBreath = in;
        whole = play(say[in][i / 2 % say[in].size()]);
        while (whole && ms() - from < last) { esp_task_wdt_reset(); vTaskDelay(pdMS_TO_TICKS(20)); whole = !interrupted(); }
    }
    gBreath = -1;
    return whole;
}

// What the server gets to know besides her words, so that it can answer about today and about the room.
static std::string about(const Director &d) {
    const Clock c = wall();
    const Habits h = habits();
    const Room r = room();
    char t[384], next[32] = "nothing";
    int at;
    if (const int i = d.day.next(c, at); i >= 0) snprintf(next, sizeof next, "%.11s at %02d:%02d", d.day.task[i].name, at / 60 % 24, at % 60);
    const char *const energy[] = {"low", "okay", "good"};
    snprintf(t, sizeof t, "Time %02d:%02d%s. Next reminder: %s. Focus today: %d of %d minutes, %d drifts%s. Energy: %s. Room: light %s, brightness %d, colour %s, fan speed %d, plug %s. You: volume %d, screen %d.",
             c.minute / 60, c.minute % 60, c.set ? "" : " (clock not set)", next, h.week[6], h.goalMinutes(), h.drifts, focusLeft() ? ", a session is running" : "",
             h.energyDay == c.day ? energy[h.energy] : "not known", r.light ? "on" : "off", r.bright, PAINTS[r.colour].name, r.wind(), r.plug ? "on" : "off", settings().volume, settings().light);
    return t;
}

// One turn with the server: ask, wait, say the answer, do what it asks for. Returns what the box has to do next itself.
static Heard converse(const Director &d, int &focusFor) {
    gTalking = true; gTalk = 2; gMood = CALM;
    std::vector<int16_t> said;
    said.swap(gClip);
    gClipReady = false;
    if (!Talk::ask(std::move(said), about(d))) return {Trigger::UNHEARD};
    while (Talk::step() != Talk::Step::DONE) {
        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(30));
        if (std::string heard; Talk::takeHeard(heard)) subtitle(heard.c_str(), true);
        Heard stop;
        for (Heard e; xQueueReceive(events, &e, 0) == pdTRUE;) if (e.t == Trigger::PHRASE || e.t == Trigger::POKE || e.t == Trigger::TOP) stop = e;
        if (stop.t != Trigger::QUIET || gMenu) { Talk::cancel(); gSub = -1; return stop.t == Trigger::PHRASE ? stop : Heard{}; }
    }
    const Talk::Answer a = Talk::take();
    if (a.end == Talk::End::PHRASE) return {Trigger::PHRASE, int16_t(a.cat)};
    if (a.end != Talk::End::REPLY) { gSub = -1; return {Trigger::UNHEARD}; }

    Heard next;
    Room r = room();
    for (const auto &x : a.reply.actions) {
        if (change(r, x)) continue;
        if (x.what == Talk::Do::VOLUME) Cloud::askVolume(x.value);
        else if (x.what == Talk::Do::SCREEN) Cloud::askLight(x.value);
        else if (x.what == Talk::Do::FOCUS) { next = {Trigger::PHRASE, int16_t(pack.cat("say.focus"))}; focusFor = x.value; }
        else if (x.what == Talk::Do::BREATHE) next = {Trigger::PHRASE, int16_t(pack.cat("say.breathe"))};
        else if (x.what == Talk::Do::TIMER) next = {Trigger::PHRASE, int16_t(pack.cat("timer." + std::to_string(x.value)))};
    }
    setRoom(r);
    static Exchange last;                          // too large for the lock and the stack together
    strlcpy(last.heard, a.heard.c_str(), sizeof last.heard); strlcpy(last.reply, a.reply.text.c_str(), sizeof last.reply);
    taskENTER_CRITICAL(&sharedLock); shared.last = last; taskEXIT_CRITICAL(&sharedLock);
    gTalk = 0;
    Talk::Wav wav;
    if (wav.read(a.wav.data(), a.wav.size())) {
        Talk::Player player(wav);
        speak(std::max<uint32_t>(1, player.samples() / FRAME), a.reply.mood, a.reply.text.c_str(), [&](int16_t (&pcm)[FRAME]) { return player.next(pcm, FRAME); });
    } else {                                       // no voice came: time to read it instead
        subtitle(a.reply.text.c_str(), false);
        gMood = a.reply.mood;
        const int steps = 30 + a.reply.text.size();
        for (int i = 0; i < steps && !interrupted(); i++) { gSaid = i * 100 / steps; esp_task_wdt_reset(); vTaskDelay(pdMS_TO_TICKS(60)); }
        gSub = -1;
    }
    return next;
}

// "Copy me": says it back in its own small voice. The recording never leaves the box.
static void repeat() {
    gTalking = true; gTalk = 0;
    std::vector<int16_t> said;
    said.swap(gClip);
    gClipReady = false;
    said = Talk::copycat(said);
    if (said.empty()) return;
    Talk::Player player(Talk::squeaky(said));
    speak(std::max<uint32_t>(1, player.samples() / FRAME), HAPPY, "", [&](int16_t (&pcm)[FRAME]) { return player.next(pcm, FRAME); });
}

static void talkTask(void *) {
    esp_task_wdt_add(nullptr);
    ESP_LOGI(TAG, "reset reason %d", int(esp_reset_reason()));
    Director director(pack, esp_random);
    director.day = pages().day;
    loadMemory(director);
    Moments moments(esp_random, ms());
    moments.plan(settings().checkins, ms());
    chime(Chime::HELLO);
    std::vector<int> lines = director.start(wall());
    bool changed = false;                          // the memory is worth saving
    uint32_t savedAt = ms();
    Day saved = director.day;
    Habits savedHabits = habits();
    Room savedRoom = room(), before, during;       // before, during: around a focus session that sets the room
    bool session = false, borrowed = false, open = false;                 // open: a conversation, she does not have to tap again
    bool copy = false;                             // and it only copies her
    int turns = 0, misses = 0;                     // a television must not keep it open
    const auto showSession = [&] {
        gFocusMs = 0; gFocusFrom = director.focusFrom(); gFocusMs = director.focusMs();
        const bool on = director.focusMs();
        if (on == session) return;
        session = on;
        Room r = room();
        if (on && r.linked) { before = r; borrowed = true; r.scene(0); during = r; setRoom(r); }
        else if (!on && borrowed) {
            borrowed = false;
            before.linked = during.linked = r.linked;
            if (!memcmp(&r, &during, sizeof r)) setRoom(before);           // she has changed something since: then it stays
        }
    };
    uint32_t openedAt = 0;                         // since when it has been waiting for an answer, 0: it is not
    const int breatheCat = pack.cat("say.breathe"), copyCat = pack.cat("say.copy");
    Profile applied{};
    uint32_t noteAt = 0;
    bool showingNote = false;
    Heard h = {};
    while (true) {                                 // until the power goes off
        // ---- the moment
        gSleep = false; gQuiet = false; gTalking = true;
        gCard = director.card();
        gLeft = gRight = gLeftSays = gRightSays = nullptr;
        if (h.t == Trigger::TASK || h.t == Trigger::TIMER) chime(Chime::REMIND, true);
        if (h.t == Trigger::BREATHED) chime(Chime::REST);
        if (h.t == Trigger::STROKE && !lines.empty()) chime(Chime::LOVE);
        bool whole = true;
        for (int l : lines) if (!(whole = play(l))) break;
        const bool breathing = whole && !lines.empty() && pack.clips[lines.back()].cat == breatheCat;
        const bool breathed = breathing && breathe();
        if (lines.empty() && h.t != Trigger::QUIET && h.t != Trigger::TIMEOUT && !open) {       // no words: just a face
            gMood = director.look(h.t);
            for (int i = 0; i < 20 && !interrupted() && !director.listening(); i++) { esp_task_wdt_reset(); vTaskDelay(pdMS_TO_TICKS(50)); }
        }
        const uint32_t patience = director.patience();
        gCopy = open && copy;
        gFree = gCopy || (settings().voice == CHAT_TOO && Talk::ready());
        if (open && !patience && whole && !(copy && turns)) chime(Chime::LISTEN, true);
        gClipReady = false; gOpen = open;
        gTalking = false;

        // ---- then her turn for a moment, then quiet until the next one
        bool asleep = false;
        openedAt = !patience ? 0 : openedAt ? openedAt : ms();
        const Choices choices = director.choices();
        gLeftSays = choices.left.section; gRightSays = choices.right.section;
        gLeft = choices.left.label; gRight = choices.right.label;
        uint32_t since = ms(), turnMs = patience ? patience : open ? (copy ? COPY_MS : TALK_MS) : lines.empty() ? 0 : COMEBACK_MS;      // since: she was last heard
        gBars = turnMs;
        gTalk = open && !patience;
        h = {};
        if (breathed) h.t = Trigger::BREATHED;
        while (h.t == Trigger::QUIET && !interrupted()) {
            esp_task_wdt_reset();
            const uint32_t now = ms();
            const Clock clock = wall();
            Profile update{};
            if (takeProfile(update) && strcmp(update.revision,applied.revision) &&
                    now-update.received < 60000) {
                if (showingNote) { gSub = -1; showingNote = false; }
                applied = update;
                director.setPlay(applied.play);
                appliedProfile(applied);
            }
            const int cloudMode=Cloud::takeMode();
            if (cloudMode>=0 && director.playful!=(cloudMode==1)) director.setPlay(cloudMode==1);
            Cloud::reportMode(director.playful);
            if (*applied.note && now-applied.received >= 30000) *applied.note = 0;
            if (showingNote) {
                if (now-noteAt >= 12000 || !director.available(now,clock) || gVoice) {
                    gSub = -1; showingNote = false;
                } else gSaid = (now-noteAt)/120;
            }
            if (gVoice) since = now;
            if (!gMenu && (director.earned || clock.set)) {               // also turns the page at midnight
                addFocus(director.earned, clock.day);
                director.earned = 0;
            }
            if (patience && now - since > patience) { h.t = Trigger::TIMEOUT; break; }
            if (patience && now - openedAt > 15 * 60000) { director.drop(); break; }      // a television keeps "talking": reminders must not wait for it
            if (turnMs && now - since > turnMs) turnMs = 0;
            if (!turnMs && open) { open = false; gOpen = false; gCopy = false; gTalk = 0; }
            if (!turnMs && !gQuiet) { gBars = false; gMic = -1; gMood = CALM; gSub = -1; gQuiet = true; }
            if ((moments.asleep(now) && !director.focusing(now)) != asleep) {
                asleep = !asleep;
                gSleep = asleep;
                bsp_display_brightness_set(asleep ? std::max(10, settings().light * 3 / 10) : settings().light);
                ESP_LOGI(TAG, "%s", asleep ? "falls asleep" : "wakes up");
            }
            if (!patience) {
                const bool running = director.focusMs();
                h = director.due(now, clock, NUDGE_MIN[settings().nudges], !gAway && !gVoice && !turnMs);
                if (running && !director.focusMs()) showSession();
                if (h.t == Trigger::QUIET && *applied.note && !turnMs && !asleep &&
                        !gVoice && director.available(now,clock) && settings().film != PLAIN) {
                    subtitle(applied.note,false);
                    *applied.note = 0;
                    noteAt = now; showingNote = true;
                }
                if (h.t == Trigger::NUDGE && gAway) h = {};
                if (h.t == Trigger::QUIET && moments.checkin(now, gAway || director.resting(now, clock))) h.t = Trigger::CHECKIN;
            }
            if (clock.set) director.day.day = clock.day;
            if (memcmp(&director.day, &saved, sizeof saved)) { saved = director.day; setDay(saved); saveBlob("day", &saved, sizeof saved); }
            if (const Habits h2 = habits(); !gMenu && memcmp(&h2, &savedHabits, sizeof h2)) { savedHabits = h2; saveBlob("habits", &h2, sizeof h2); }
            if (const Room r = room(); !gMenu && memcmp(&r, &savedRoom, sizeof r)) { savedRoom = r; saveBlob("room", &r, sizeof r); }
            if (changed && now - savedAt > 10 * 60000) { savedAt = now; changed = false; saveMemory(director); }      // not oftener: it wears the flash
            vTaskDelay(pdMS_TO_TICKS(30));
        }
        if (showingNote) { showingNote = false; if (!gHers) gSub = -1; }
        gQuiet = false; gBars = false; gOpen = false; gCopy = false; gTalk = 0;

        // ---- what was it? A cry for help counts for more than anything, a word for more than a bump.
        const int crisis = pack.cat("say.crisis");
        const auto weight = [&](const Heard &e) { return e.t == Trigger::PHRASE ? (e.cat == crisis ? 3 : 2) : e.t == Trigger::TASK || e.t == Trigger::TIMER ? 2 : 1; };
        for (Heard e; xQueueReceive(events, &e, 0) == pdTRUE;) if (weight(e) >= weight(h)) h = e;
        if (asleep) bsp_display_brightness_set(settings().light);
        if (gMenu) {
            gSleep = false;
            gLeft = gRight = gLeftSays = gRightSays = nullptr;
            while (gMenu) { esp_task_wdt_reset(); vTaskDelay(pdMS_TO_TICKS(50)); }
            xQueueReset(events);
            moments.plan(settings().checkins, ms());
            director.drop();                                              // a reminder left open comes back by itself
            saved = director.day = pages().day;
            const int picked = gPicked.exchange(-1);
            open = false;
            if (h.t != Trigger::PHRASE || h.cat != crisis) h = picked == END_SESSION ? Heard{Trigger::FOCUSEND} : picked >= 0 ? Heard{Trigger::PHRASE, int16_t(picked)} : Heard{};
            if (picked == START_TALK || picked == START_COPY) { copy = picked == START_COPY; open = true; turns = misses = 0; lines.clear(); continue; }
        }
        const bool chatter = h.t == Trigger::SPOKE || h.t == Trigger::WHISPER || h.t == Trigger::LAUGHED || h.t == Trigger::LOUD;
        int focusFor = 0;
        if (chatter && !patience && open && copy) { if (gClipReady) repeat(); h = {}; }
        else if (chatter && !patience) h = !open ? Heard{} : gClipReady ? converse(director, focusFor) : Heard{Trigger::UNHEARD};      // not in a conversation: that was meant for somebody else
        if (chatter && open) {
            misses = h.t == Trigger::UNHEARD ? misses + 1 : 0;
            if (misses >= TALK_MISSES || ++turns >= (copy ? COPY_TURNS : TALK_TURNS)) open = false;
        }
        if (h.t == Trigger::PHRASE) {
            Room r = room();
            if (const char *done = r.say(pack.cats[h.cat].c_str())) { setRoom(r); h.cat = pack.cat(done); }
            for (const char *end : {"say.stop", "say.bye", "say.crisis", "say.focus", "say.breathe"}) if (h.cat == pack.cat(end)) open = false;
        }
        if (h.t != Trigger::CHECKIN && h.t != Trigger::NUDGE) moments.happened(ms());
        director.focusMin = focusFor ? focusFor : habits().length;
        lines = director.react(h, ms(), wall(), asleep);
        showSession();
        if (h.t == Trigger::PHRASE && h.cat == copyCat && copyCat >= 0) { copy = open = true; turns = misses = 0; }
        if (std::exchange(director.listen, false)) { copy = copy && open; open = true; turns = misses = 0; }
        changed = true;
        if (h.t == Trigger::PHRASE) vTaskDelay(pdMS_TO_TICKS(300));        // long enough to read what it heard
    }
}

extern "C" void app_main() {
    // Leave internal RAM for DMA, task stacks and radio allocations. The speech
    // model and general-purpose buffers can use the BOX-3's external RAM.
    heap_caps_malloc_extmem_enable(256);
    events = xQueueCreate(16, sizeof(Heard));
    const bool initRoutine = load();

    esp_lcd_panel_handle_t panel = nullptr;
    esp_lcd_panel_io_handle_t io = nullptr;
    const bsp_display_config_t display = {.max_transfer_sz = SCREEN_W * 20 * 2};
    ESP_ERROR_CHECK(bsp_display_new(&display, &panel, &io));
    esp_lcd_panel_disp_on_off(panel, true);
    xTaskCreatePinnedToCore(faceTask, "face", 7168, panel, 4, nullptr, 0);
    bsp_display_brightness_set(settings().light);

    voices = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "voice");
    if (!voices || !pack.load(readPack)) {
        ESP_LOGE(TAG, "No voices on the box. Run ../merge.py, then a full idf.py flash.");
        gMood = CARE;
        return;                                    // the face stays on
    }
    ESP_LOGI(TAG, "%d lines, %d phrases", int(pack.clips.size()), int(pack.phrases.size()));
    Pages p = pages();
    p.day.align(pack.tasks());
    if (initRoutine) {
        p.day.startRoutineIfNew();
        saveBlob("day", &p.day, sizeof p.day);
    }
    ESP_LOGI(TAG, "daily routine %s, %d reminders enabled", p.day.automatic ? "on" : "off",
             int(std::count_if(p.day.task, p.day.task + p.day.count, [](const Task &t) { return t.on(); })));
    set(p);
    xTaskCreatePinnedToCore(inputTask, "input", 7168, nullptr, 5, nullptr, 0);     // needs the pack and the tasks

    openSound();
    gTalking = true;                               // the first line is on its way
    // MultiNet builds a temporary command graph. Don't start Wi-Fi at that peak.
    if (xTaskCreatePinnedToCore(earsTask, "ears", 12288, xTaskGetCurrentTaskHandle(), 6, nullptr, 1) != pdPASS) {
        ESP_LOGE(TAG, "Cannot start audio task");
        return;
    }
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    Talk::start([](const std::string &said) { return pack.find(said); });
    startLink();
    xTaskCreatePinnedToCore(talkTask, "talk", 24576, nullptr, 5, nullptr, 1);
}
