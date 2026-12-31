// CircuitDigest Cloud via the Anedya MQTT device protocol. Optional and independent of HTTPS.
#include "cloud.h"
#include <atomic>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "mqtt_client.h"
#include "nvs.h"
#include "cJSON.h"

extern const char cloudRoot[] asm("_binary_anedya_ca_pem_start");

namespace Cloud {
namespace {
struct Config {
    char id[37]{}, password[160]{}, region[25]{};
    char host[64]{}, updates[108]{}, data[108]{}, heartbeat[108]{}, errors[80]{}, response[80]{};
};
Config config;
std::atomic<bool> connected{false}, play{false};
std::atomic<int> mode{-1}, light{-1}, volume{-1}, currentLight{80};
struct Switch { Thing t; int v; };
QueueHandle_t switches=nullptr, rooms=nullptr, senses=nullptr;   // from the dashboard; the room as it is now
bool load() {
    nvs_handle_t h;
    if (nvs_open_from_partition("pairing","ghost",NVS_READONLY,&h)!=ESP_OK) return false;
    auto read=[&](const char *name,char *dst,size_t n) {
        return nvs_get_str(h,name,dst,&n)==ESP_OK && n>1;
    };
    bool ok=read("cdc_id",config.id,sizeof config.id) &&
            read("cdc_key",config.password,sizeof config.password) &&
            read("cdc_region",config.region,sizeof config.region);
    nvs_close(h);
    if (!ok || strlen(config.id)!=36 ||
        strspn(config.id,"abcdefABCDEF0123456789-")!=36 ||
        strspn(config.region,"abcdefghijklmnopqrstuvwxyz0123456789-")!=strlen(config.region)) return false;
    snprintf(config.host,sizeof config.host,"mqtt.%s.anedya.io",config.region);
    snprintf(config.updates,sizeof config.updates,"$anedya/device/%s/valuestore/updates/json",config.id);
    snprintf(config.data,sizeof config.data,"$anedya/device/%s/submitdata/json",config.id);
    snprintf(config.heartbeat,sizeof config.heartbeat,"$anedya/device/%s/heartbeat/json",config.id);
    snprintf(config.errors,sizeof config.errors,"$anedya/device/%s/errors",config.id);
    snprintf(config.response,sizeof config.response,"$anedya/device/%s/response",config.id);
    return true;
}

void onEvent(void *,esp_event_base_t,int32_t eventId,void *data) {
    auto event=static_cast<esp_mqtt_event_handle_t>(data);
    if (eventId==MQTT_EVENT_CONNECTED) {
        ESP_LOGI("cloud","MQTT connected");
        if (esp_mqtt_client_subscribe(event->client,config.errors,1)<0 ||
            esp_mqtt_client_subscribe(event->client,config.response,1)<0)
            ESP_LOGW("cloud","MQTT response subscription failed");
        if (esp_mqtt_client_subscribe(event->client,config.updates,1)<0)
            ESP_LOGW("cloud","MQTT subscription failed");
        connected=true;
        return;
    }
    if (eventId==MQTT_EVENT_PUBLISHED) ESP_LOGI("cloud","MQTT publish acknowledged id=%d",event->msg_id);
    if (eventId==MQTT_EVENT_DISCONNECTED || eventId==MQTT_EVENT_ERROR) connected=false;
    if (eventId!=MQTT_EVENT_DATA || !event->topic || !event->data || event->retain ||
        event->current_data_offset!=0 || event->data_len!=event->total_data_len ||
        event->data_len<=0 || event->data_len>512) return;
    auto on=[&](const char *topic) {
        return size_t(event->topic_len)==strlen(topic) && !memcmp(event->topic,topic,event->topic_len);
    };
    char body[513]{};
    memcpy(body,event->data,event->data_len);
    if (strlen(body)!=size_t(event->data_len)) return;
    auto root=cJSON_ParseWithOpts(body,nullptr,true);
    if (!root) return;
    if (!on(config.updates)) {
        auto code=cJSON_GetObjectItemCaseSensitive(root,"errorcode");
        if (!code) code=cJSON_GetObjectItemCaseSensitive(root,"errorCode");
        if (on(config.errors) || cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(root,"success")))
            ESP_LOGW("cloud","Service rejected request, code=%d",cJSON_IsNumber(code)?code->valueint:-1);
        else if (on(config.response) && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"success")))
            ESP_LOGI("cloud","Service confirmed request");
        cJSON_Delete(root);
        return;
    }
    auto key=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"key"));
    auto val=cJSON_GetObjectItemCaseSensitive(root,"value");
    const bool number=cJSON_IsNumber(val);
    Switch s;
    if ((number || cJSON_IsBool(val)) && roomKey(key,number ? val->valuedouble : cJSON_IsTrue(val),s.t,s.v))
        xQueueSend(switches,&s,0);
    else if (number) {
        switch (validate(key,val->valuedouble)) {
            case Control::Mode: mode.store(val->valueint); break;
            case Control::Brightness: light.store(val->valueint); break;
            case Control::Volume: volume.store(val->valueint); break;
            default: break;
        }
    }
    cJSON_Delete(root);
}

void run(void *) {
    esp_mqtt_client_config_t cfg{};
    cfg.broker.address.hostname=config.host;
    cfg.broker.address.port=8883;
    cfg.broker.address.transport=MQTT_TRANSPORT_OVER_SSL;
    cfg.broker.verification.certificate=cloudRoot;
    cfg.credentials.client_id=config.id;
    cfg.credentials.username=config.id;
    cfg.credentials.authentication.password=config.password;
    cfg.session.keepalive=60;
    cfg.network.reconnect_timeout_ms=30000;
    cfg.network.timeout_ms=8000;
    cfg.outbox.limit=2048;
    auto client=esp_mqtt_client_init(&cfg);
    if (!client || esp_mqtt_client_register_event(client,MQTT_EVENT_ANY,onEvent,nullptr)!=ESP_OK ||
        esp_mqtt_client_start(client)!=ESP_OK) {
        if (client) esp_mqtt_client_destroy(client);
        ESP_LOGW("cloud","MQTT unavailable. Local controls remain active.");
        vTaskDelete(nullptr);
        return;
    }
    Schedule beat,sample,room,sense;
    Sense felt,told2;
    bool feels=false;
    Room seen,sent;
    bool known=false, told=false;
    unsigned id=0;
    while (true) {
        const int64_t us=esp_timer_get_time();
        const uint32_t now=uint32_t(us/1000);
        if (connected.load() && beat.due(now,HEARTBEAT_MS)) {
            esp_mqtt_client_publish(client,config.heartbeat,"{}",2,0,0);
            beat.mark(now);
        }
        if (connected.load() && sample.due(now,SAMPLE_MS)) {
            wifi_ap_record_t ap{};
            char message[384]{};
            if (esp_wifi_sta_get_ap_info(&ap)==ESP_OK &&
                telemetry(message,sizeof message,ap.rssi,unsigned(us/60000000),currentLight.load(),play.load())) {
                int id=esp_mqtt_client_enqueue(client,config.data,message,0,1,0,true);
                if (id>=0) ESP_LOGI("cloud","Telemetry queued id=%d RSSI=%d uptime=%u brightness=%d mode=%d",
                                    id,int(ap.rssi),unsigned(us/60000000),currentLight.load(),int(play.load()));
                else ESP_LOGW("cloud","Telemetry queue failed");
                sample.mark(now); // throttle attempts even when the queue is full
            }
        }
        if (xQueueReceive(rooms,&seen,0)==pdTRUE) known=true;
        if (connected.load() && known && (!told || memcmp(&seen,&sent,sizeof sent)) && room.due(now,ROOM_MS)) {
            char message[640];
            if (roomTelemetry(message,sizeof message,seen,++id) &&
                esp_mqtt_client_enqueue(client,config.data,message,0,1,0,true)>=0) { sent=seen; told=true; }
            else ESP_LOGW("cloud","Room update not queued");
            room.mark(now);
        }
        if (xQueueReceive(senses,&felt,0)==pdTRUE) feels=true;
        if (connected.load() && feels && sense.due(now,felt.differs(told2) ? SENSE_SOON_MS : SENSE_MS)) {
            char message[800];
            if (senseTelemetry(message,sizeof message,felt,++id) &&
                esp_mqtt_client_enqueue(client,config.data,message,0,1,0,true)>=0) told2=felt;
            else ESP_LOGW("cloud","Sensor update not queued");
            sense.mark(now);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
} // namespace
void start() {
    if (!load()) return;
    switches=xQueueCreate(8,sizeof(Switch));
    rooms=xQueueCreate(1,sizeof(Room));
    senses=xQueueCreate(1,sizeof(Sense));
    if (!switches || !rooms || !senses || xTaskCreate(run,"cdc",6144,nullptr,1,nullptr)!=pdPASS)
        ESP_LOGW("cloud","No memory for optional cloud task");
}
int takeMode() { return mode.exchange(-1); }
bool takeRoom(Thing &t, int &v) {
    Switch s;
    if (!switches || xQueueReceive(switches,&s,0)!=pdTRUE) return false;
    t=s.t; v=s.v;
    return true;
}
void reportRoom(const Room &r) { if (rooms) xQueueOverwrite(rooms,&r); }
void reportSense(const Sense &s) { if (senses) xQueueOverwrite(senses,&s); }
int takeLight() { return light.exchange(-1); }
int takeVolume() { return volume.exchange(-1); }
void askLight(int v) { light=v; }
void askVolume(int v) { volume=v; }
void reportMode(bool active) { play=active; }
void reportLight(int value) { currentLight=value; }
} // namespace Cloud
