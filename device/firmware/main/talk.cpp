// The three calls of a conversation, one after the other, away from the screen and the sound.
#include "talk.h"
#include <atomic>
#include <mutex>
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "link.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace Talk {
namespace {
constexpr const char *TAG = "talk";
constexpr uint32_t FORGET_MS = 5 * 60000;          // after this long it is a new conversation
Config config;
bool configured = false;
TaskHandle_t worker = nullptr;
std::function<int(const std::string &)> known;
std::atomic<Step> now{Step::IDLE};
std::atomic<bool> stop{false}, failed{false}, fresh{false};
std::mutex lock;                                   // for the four below
std::vector<int16_t> clip;
std::string state, heard;
Answer answer;
History history;                                   // only the worker
uint32_t talkedAt = 0;

uint32_t ms() { return esp_timer_get_time() / 1000; }

struct Part { const void *data; size_t size; };

bool post(const std::string &url, const char *key, const char *type, std::initializer_list<Part> parts, std::string &out, size_t limit) {
    out.clear();
    esp_http_client_config_t c{};
    c.url = url.c_str();
    c.method = HTTP_METHOD_POST;
    c.crt_bundle_attach = esp_crt_bundle_attach;
    c.timeout_ms = 4000;                           // to connect
    c.disable_auto_redirect = true;                // her voice goes where she said, nowhere else
    c.buffer_size = 2048; c.buffer_size_tx = 1024;
    const std::unique_ptr<esp_http_client, decltype(&esp_http_client_cleanup)> client(esp_http_client_init(&c), esp_http_client_cleanup);
    if (!client) return false;
    auto h = client.get();
    size_t total = 0;
    for (auto &p : parts) total += p.size;
    esp_http_client_set_header(h, "Content-Type", type);
    if (*key) esp_http_client_set_header(h, "Authorization", (std::string("Bearer ") + key).c_str());
    if (esp_http_client_open(h, total) != ESP_OK) return false;
    for (auto &p : parts) for (size_t at = 0; at < p.size;) {
        if (stop) return false;
        const int n = esp_http_client_write(h, static_cast<const char *>(p.data) + at, std::min<size_t>(p.size - at, 4096));
        if (n <= 0) return false;
        at += n;
    }
    esp_http_client_set_timeout_ms(h, 500);        // short, so that a tap ends it soon
    const uint32_t from = ms();
    int64_t length;
    while ((length = esp_http_client_fetch_headers(h)) == -ESP_ERR_HTTP_EAGAIN) if (stop || ms() - from > 20000) return false;
    const int status = esp_http_client_get_status_code(h);
    if (length < 0 || status != 200) { ESP_LOGW(TAG, "the server said %d", status); return false; }
    if (length > int64_t(limit)) return false;
    if (length > 0) out.reserve(length);
    char piece[1024];
    while (!stop && ms() - from < 40000) {
        const int n = esp_http_client_read(h, piece, sizeof piece);
        if (n == -ESP_ERR_HTTP_EAGAIN) continue;
        if (n < 0) return false;
        if (!n) return esp_http_client_is_complete_data_received(h) && !out.empty();
        if (out.size() + n > limit) return false;
        out.append(piece, n);
    }
    return false;
}

Answer converse(const std::vector<int16_t> &said, const std::string &about) {
    Answer a;
    std::string body;
    const uint32_t t0 = ms();
    const std::string head = formHead(config) + wavHeader(said.size()), tail = formTail(), type = std::string("multipart/form-data; boundary=") + BOUNDARY;
    if (!post(std::string(config.speech) + "/audio/transcriptions", config.speechKey, type.c_str(),
              {{head.data(), head.size()}, {said.data(), said.size() * 2}, {tail.data(), tail.size()}}, body, TEXT_LIMIT) || !readHeard(body, a.heard)) return a;
    const uint32_t t1 = ms();
    if (plain(a.heard).empty()) { a.end = End::NOTHING; return a; }
    { std::lock_guard<std::mutex> g(lock); heard = a.heard; }
    fresh = true;
    // Danger first, then whatever the box can do on its own. Neither is left to the model.
    a.cat = known(danger(a.heard) ? "suicide" : plain(a.heard));
    if (a.cat >= 0) { a.end = End::PHRASE; return a; }
    now = Step::THINKING;
    if (ms() - talkedAt > FORGET_MS) history.turns.clear();
    const std::string question = chatBody(config, history, a.heard, about);
    if (!post(std::string(config.chat) + "/chat/completions", config.chatKey, "application/json", {{question.data(), question.size()}}, body, TEXT_LIMIT) ||
        !readReply(body, a.reply)) return a;
    const uint32_t t2 = ms();
    if (a.reply.crisis) { a.cat = known("suicide"); a.end = End::PHRASE; return a; }
    history.add(a.heard, a.reply.text); talkedAt = ms();
    a.end = End::REPLY;                            // from here on the words are there, with or without a voice
    const std::string words = speechBody(config, a.reply.text);
    if (post(std::string(config.speech) + "/audio/speech", config.speechKey, "application/json", {{words.data(), words.size()}}, body, WAV_LIMIT))
        a.wav.assign(body.begin(), body.end());
    ESP_LOGI(TAG, "heard in %d ms, answer in %d ms, voice in %d ms, free %d kB inside, %d kB outside", int(t1 - t0), int(t2 - t1), int(ms() - t2),
             int(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), int(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    return a;
}

void run(void *) {
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        std::vector<int16_t> said;
        std::string about;
        { std::lock_guard<std::mutex> g(lock); said.swap(clip); about.swap(state); }
        Answer a = converse(said, about);
        failed = a.end == End::FAILED && !stop;
        std::lock_guard<std::mutex> g(lock);
        answer = std::move(a);
        now = stop ? Step::IDLE : Step::DONE;
    }
}

bool load() {
    nvs_handle_t h;
    if (nvs_flash_init_partition("pairing") != ESP_OK || nvs_open_from_partition("pairing", "ghost", NVS_READONLY, &h) != ESP_OK) return false;
    const auto read = [&](const char *name, char *to, size_t n) { return nvs_get_str(h, name, to, &n) == ESP_OK && *to; };
    const bool all = read("say_url", config.speech, sizeof config.speech) && read("chat_url", config.chat, sizeof config.chat) &&
                     read("stt", config.stt, sizeof config.stt) && read("llm", config.model, sizeof config.model) &&
                     read("tts", config.tts, sizeof config.tts) && read("voice", config.voice, sizeof config.voice);
    read("say_key", config.speechKey, sizeof config.speechKey); read("chat_key", config.chatKey, sizeof config.chatKey);
    nvs_close(h);
    if (all && !(allowed(config.speech) && allowed(config.chat))) { ESP_LOGE(TAG, "only https, or http on the local network"); return false; }
    return all;
}
bool online() {
    esp_netif_ip_info_t ip{};
    auto net = esp_netif_get_default_netif();
    return net && esp_netif_get_ip_info(net, &ip) == ESP_OK && ip.ip.addr && (networkTime() || (isLan(config.speech) && isLan(config.chat)));      // certificates need the date
}
}  // namespace

void start(std::function<int(const std::string &)> phrase) {
    known = std::move(phrase);
    if (!load()) return;
    // The stack is in the external memory: Wi-Fi and sound need the internal one.
    configured = xTaskCreatePinnedToCoreWithCaps(run, "chat", 12288, nullptr, 3, &worker, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
    if (!configured) ESP_LOGW(TAG, "no memory for conversations");
}
bool ready() { return configured && online(); }
int link() { return !configured ? 0 : !online() ? 1 : failed ? 3 : 2; }
bool ask(std::vector<int16_t> &&said, const std::string &about) {
    if (now != Step::IDLE || !ready()) return false;
    { std::lock_guard<std::mutex> g(lock); clip = std::move(said); state = about; }
    stop = fresh = false;
    now = Step::HEARING;
    xTaskNotifyGive(worker);
    return true;
}
Step step() { return now; }
bool takeHeard(std::string &to) {
    if (!fresh.exchange(false)) return false;
    std::lock_guard<std::mutex> g(lock);
    to = heard;
    return true;
}
Answer take() {
    std::lock_guard<std::mutex> g(lock);
    Answer a = std::move(answer);
    answer = {};
    now = Step::IDLE;
    return a;
}
void cancel() {
    std::lock_guard<std::mutex> g(lock);
    stop = true;
    if (now == Step::DONE) { answer = {}; now = Step::IDLE; }
}
}  // namespace Talk
