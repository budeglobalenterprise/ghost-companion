// A provisioned box pulls a bounded profile. No mic, tasks, or sensor events leave it here; conversations are in talk.cpp.
#include "link.h"
#include "cloud.h"
#include "talk.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "cJSON.h"

namespace {
QueueHandle_t incoming = nullptr, receipts = nullptr;
std::atomic<bool> synced{false};
int32_t offset = 0;
char endpoint[196]{}, key[68]{};
struct Reply { char data[768]{}; size_t length=0; bool overflow=false; };

esp_err_t collect(esp_http_client_event_t *event) {
    if (event->event_id == HTTP_EVENT_ON_DATA) {
        auto &r = *static_cast<Reply*>(event->user_data);
        if (event->data_len < 0 || size_t(event->data_len) >= sizeof r.data - r.length) {
            r.overflow=true;
            return ESP_FAIL;
        }
        memcpy(r.data+r.length,event->data,event->data_len);
        r.length += event->data_len;
    }
    return ESP_OK;
}

bool poll(const Profile &ack, Profile &out) {
    Reply reply;
    esp_http_client_config_t config{};
    config.url=endpoint;
    config.method=HTTP_METHOD_POST;
    config.crt_bundle_attach=esp_crt_bundle_attach;
    config.timeout_ms=8000;
    config.disable_auto_redirect=true;
    config.user_data=&reply;
    config.event_handler=collect;
    auto client=esp_http_client_init(&config);
    if (!client) return false;
    char body[128]{};
    if (*ack.revision)
        snprintf(body,sizeof body,"{\"firmware\":\"companion-0.1\",\"applied\":\"%s\"}",ack.revision);
    else strcpy(body,"{\"firmware\":\"companion-0.1\"}");
    bool ok=esp_http_client_set_header(client,"Content-Type","application/json")==ESP_OK &&
        esp_http_client_set_header(client,"X-Device-Key",key)==ESP_OK &&
        esp_http_client_set_post_field(client,body,strlen(body))==ESP_OK &&
        esp_http_client_perform(client)==ESP_OK && !reply.overflow &&
        esp_http_client_get_status_code(client)==200;
    esp_http_client_cleanup(client);
    if (!ok || reply.length!=strlen(reply.data)) return false;
    auto root=cJSON_ParseWithOpts(reply.data,nullptr,true);
    if (!root) return false;
    auto get=[&](const char *k){return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,k));};
    ok=decodeProfile(out,get("revision"),get("mode"),get("note"));
    cJSON_Delete(root);
    return ok;
}

bool loadConfig(wifi_config_t &network) {
    if (nvs_flash_init_partition("pairing")!=ESP_OK) return false;
    nvs_handle_t h;
    if (nvs_open_from_partition("pairing","ghost",NVS_READONLY,&h)!=ESP_OK) return false;
    auto read=[&](const char *k,void *buf,size_t len){
        return nvs_get_str(h,k,static_cast<char*>(buf),&len)==ESP_OK;
    };
    bool ok=read("ssid",network.sta.ssid,sizeof network.sta.ssid) &&
        read("password",network.sta.password,sizeof network.sta.password) &&
        nvs_get_i32(h,"offset",&offset)==ESP_OK;
    const bool https=read("endpoint",endpoint,sizeof endpoint) && read("token",key,sizeof key)
        && !strncmp(endpoint,"https://",8) && !strncmp(key,"gc_",3) && strlen(key)==67;
    if (!https) endpoint[0]=0;
    size_t size=0;
    const bool mqtt=nvs_get_str(h,"cdc_id",nullptr,&size)==ESP_OK && size==37;
    nvs_close(h);
    return ok && (https || mqtt || Talk::link()) && offset>=-720 && offset<=840;
}

void linkTask(void *) {
    wifi_config_t network{};
    if (!loadConfig(network)) return;
    wifi_init_config_t cfg=WIFI_INIT_CONFIG_DEFAULT();
    cfg.static_rx_buf_num=6;
    cfg.dynamic_rx_buf_num=16;
    cfg.dynamic_tx_buf_num=16;
    // Let the talk task allocate its stack and playback buffers first.
    vTaskDelay(pdMS_TO_TICKS(1500));
    const size_t free=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    ESP_LOGI("ghost","internal RAM before Wi-Fi: %u KiB",unsigned(free/1024));
    if (free < 55*1024) {
        ESP_LOGW("ghost","Skipping Wi-Fi to preserve local audio");
        return;
    }
    if (esp_netif_init()!=ESP_OK || esp_event_loop_create_default()!=ESP_OK) return;
    auto net=esp_netif_create_default_wifi_sta();
    network.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
    if (!net || esp_wifi_init(&cfg)!=ESP_OK || esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK ||
        esp_wifi_set_mode(WIFI_MODE_STA)!=ESP_OK ||
        esp_wifi_set_config(WIFI_IF_STA,&network)!=ESP_OK || esp_wifi_start()!=ESP_OK) {
        ESP_LOGW("ghost","Wi-Fi unavailable");
        return;
    }
    ESP_LOGI("ghost","Wi-Fi started");
    bool ntp=false, cloudStarted=false;
    unsigned delay=10;
    Profile ack{};
    while (true) {
        esp_netif_ip_info_t ip{};
        bool ok=false;
        if (esp_netif_get_ip_info(net,&ip)!=ESP_OK || !ip.ip.addr) {
            esp_wifi_connect();
        } else {
            if (!ntp) {
                esp_sntp_config_t timeConfig=ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
                timeConfig.sync_cb=[](struct timeval *){
                    if (!synced.exchange(true)) ESP_LOGI("ghost", "clock ready (network)");
                };
                ntp=esp_netif_sntp_init(&timeConfig)==ESP_OK;
            }
            if (synced.load() && !cloudStarted) {
                Cloud::start();
                cloudStarted=true;
            }
            if (synced.load() && !*endpoint) ok=true;
            if (synced.load() && *endpoint) {
                Profile receipt{}, next{};
                if (xQueueReceive(receipts,&receipt,0)==pdTRUE) ack=receipt;
                ok=poll(ack,next);
                if (ok && strcmp(ack.revision,next.revision)) {
                    next.received=esp_timer_get_time()/1000;
                    xQueueOverwrite(incoming,&next);
                }
            }
        }
        // Check the initial Wi-Fi connection and time sync promptly, then back off.
        delay=ok ? 30 : !synced.load() && esp_timer_get_time() < 30000000 ? 2 : std::min(300u,delay*2);
        vTaskDelay(pdMS_TO_TICKS(delay*1000+esp_random()%3000));
    }
}
} // namespace

void startLink() {
    incoming=xQueueCreate(1,sizeof(Profile));
    receipts=xQueueCreate(1,sizeof(Profile));
    if (incoming && receipts)
        xTaskCreate([](void*){linkTask(nullptr); vTaskDelete(nullptr);},"profile",12288,nullptr,2,nullptr);
}
bool takeProfile(Profile &p) {
    return incoming && xQueueReceive(incoming,&p,0)==pdTRUE;
}
void appliedProfile(const Profile &p) {
    if (receipts) xQueueOverwrite(receipts,&p);
}
bool networkTime() { return synced.load(); }
int utcOffsetMinutes() { return offset; }
