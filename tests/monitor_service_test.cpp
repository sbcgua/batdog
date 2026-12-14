#define BATDOG_MONITOR_HOST_TEST
#include "../main/monitor_service.cpp"
#include <cassert>
#include <map>
#include <string>
#include <vector>
namespace {
std::map<std::string,std::vector<uint8_t>> disk;
bool writable=true, busy=false;
unsigned writes=0;
int64_t now=1000;
battery::Completion callback=nullptr;
void *callback_context=nullptr;
const char *settings(const char *json) {
    auto *body=cJSON_Parse(json); cJSON *response=nullptr;
    const char *error=monitor_service::action("/api/settings",body,response);
    cJSON_Delete(response); cJSON_Delete(body); return error;
}
}
SemaphoreHandle_t xSemaphoreCreateMutex() { return reinterpret_cast<void *>(1); }
int xSemaphoreTake(SemaphoreHandle_t,int) { return 1; }
int xSemaphoreGive(SemaphoreHandle_t) { return 1; }
int64_t esp_timer_get_time() { return now*1000; }
uint32_t esp_get_free_heap_size() { return 90000; }
const esp_app_desc_t *esp_app_get_description() { static esp_app_desc_t value{"0.5.0"}; return &value; }
const char *esp_err_to_name(int) { return "mock_error"; }
esp_err_t nvs_flash_init() { return ESP_OK; }
esp_err_t nvs_open(const char *,int,nvs_handle_t *h) { *h=1; return ESP_OK; }
esp_err_t nvs_get_blob(nvs_handle_t,const char *key,void *value,size_t *size) {
    auto it=disk.find(key); if(it==disk.end()) return ESP_ERR_NVS_NOT_FOUND;
    if(*size<it->second.size()) return ESP_FAIL;
    *size=it->second.size(); std::memcpy(value,it->second.data(),*size); return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t,const char *key,const void *value,size_t n) {
    if(!writable) return ESP_FAIL;
    const auto *bytes=static_cast<const uint8_t *>(value); disk[key]={bytes,bytes+n}; ++writes; return ESP_OK;
}
esp_err_t nvs_get_u32(nvs_handle_t h,const char *key,uint32_t *value) { size_t n=4; return nvs_get_blob(h,key,value,&n); }
esp_err_t nvs_set_u32(nvs_handle_t h,const char *key,uint32_t value) { return nvs_set_blob(h,key,&value,4); }
esp_err_t nvs_commit(nvs_handle_t) { return writable?ESP_OK:ESP_FAIL; }
void nvs_close(nvs_handle_t) {}
namespace battery_ble {
bool is_busy() { return busy; }
bool is_faulted() { return false; }
const char *scan(battery::Completion cb,void *ctx) { callback=cb; callback_context=ctx; busy=true; return "ble accepted"; }
const char *read_address(const battery::Discovery &,battery::Completion cb,void *ctx) { return scan(cb,ctx); }
}
namespace network_services {
int64_t unix_ms_at(uint64_t ms) { return 1700000000000LL + int64_t(ms); }
}
void run_next(const battery::Result &result) {
    assert(!busy);
    monitor_service::poll();
    assert(busy && callback);
    busy = false;
    callback(result, callback_context);
}
void optional_settings(const monitor::Config &config, const battery::Result &good) {
    auto &store = monitor_service::store;
    char key[16], id[18];
    monitor_service::capacity_key(0, key);
    monitor::identity(config.entries[0].address, id, sizeof(id));
    assert(nvs_set_u32(1, key, 999) == ESP_OK);
    assert(nvs_set_u32(1, "interval_min", 61) == ESP_OK);
    const auto before = disk;
    const unsigned saved_writes = writes;
    assert(monitor_service::initialize() && store.interval_minutes == 5);
    assert(store.nominal_ah[1] == 50); // A valid override after the bad entry still loads.
    auto reading = good;
    reading.sample.remaining_ah = 40;
    run_next(reading);
    run_next(reading);
    auto *state = monitor_service::snapshot();
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(state, "available")));
    auto *monitoring = cJSON_GetObjectItemCaseSensitive(state, "monitoring");
    assert(cJSON_HasObjectItem(monitoring, "interval_error"));
    auto *batteries = cJSON_GetObjectItemCaseSensitive(state, "batteries");
    auto *first = cJSON_GetArrayItem(batteries, 0);
    auto *second = cJSON_GetArrayItem(batteries, 1);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(first, "has_sample")));
    assert(cJSON_HasObjectItem(first, "capacity_error"));
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(first, "estimate_hours")));
    assert(!cJSON_HasObjectItem(second, "capacity_error"));
    assert(cJSON_GetObjectItemCaseSensitive(second, "estimate_hours")->valuedouble == 2);
    cJSON_Delete(state);
    auto *details = monitor_service::detail(id);
    auto *stats = cJSON_GetObjectItemCaseSensitive(details, "analytics");
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(stats, "nominal_capacity_ah")));
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(stats, "estimate_hours")));
    assert(!std::strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(stats, "capacity_source")), "unavailable"));
    cJSON_Delete(details);

    // A failed repair must leave the warnings and all persisted settings intact.
    writable = false;
    assert(!std::strcmp(settings("{\"interval_minutes\":5}"), "settings_storage_failed"));
    assert(!std::strcmp(monitor_service::set_capacity(0, 100), "capacity_storage_failed"));
    assert(monitor_service::interval_error && store.nominal_ah[0] == monitor_service::kUnavailableAh);
    writable = true;
    assert(disk == before && writes == saved_writes);
    assert(!settings("{\"interval_minutes\":5}") && !monitor_service::interval_error);

    // Removing/re-adding an identity must neither leak the fault to another pack nor mask it.
    assert(!store.remove(0) && store.nominal_ah[0] == 50);
    uint32_t scan_id, add_id;
    assert(!store.scan(scan_id));
    battery::Result scan;
    scan.scan = true;
    scan.device_count = 1;
    scan.devices[0].address = config.entries[0].address;
    scan.devices[0].candidate = scan.devices[0].connectable = true;
    run_next(scan);
    assert(!store.add(scan_id, config.entries[0], add_id));
    run_next(reading);
    assert(store.nominal_ah[1] == monitor_service::kUnavailableAh);
    assert(disk[key] == before.at(key));

    // Time to empty depends only on remaining Ah and measured current.
    uint32_t refresh_id;
    assert(!store.refresh(1, now, false, refresh_id));
    reading.sample.current_a = -5;
    run_next(reading);
    details = monitor_service::detail(id);
    stats = cJSON_GetObjectItemCaseSensitive(details, "analytics");
    assert(cJSON_GetObjectItemCaseSensitive(stats, "estimate_hours")->valuedouble == 8);
    cJSON_Delete(details);
    assert(!store.refresh(1, now, false, refresh_id));
    run_next(good);
    char command[80];
    std::snprintf(command, sizeof(command), "monitor capacity %s 100", id);
    assert(monitor_service::command(command));
    details = monitor_service::detail(id);
    assert(!cJSON_HasObjectItem(details, "capacity_error"));
    stats = cJSON_GetObjectItemCaseSensitive(details, "analytics");
    assert(cJSON_GetObjectItemCaseSensitive(stats, "estimate_hours")->valuedouble == 5);
    cJSON_Delete(details);
    assert(monitor_service::initialize() && store.interval_minutes == 5 && !monitor_service::interval_error);
    assert(store.nominal_ah[0] == 50 && store.nominal_ah[1] == 100);

    // A read error is distinct from an absent key. A valid Off setting still applies.
    assert(!settings("{\"interval_minutes\":0}"));
    disk[key] = {0, 0, 0, 0, 0}; // Too large for the mock NVS uint32_t read.
    assert(monitor_service::initialize() && !monitor_service::interval_error && store.interval_minutes == 0);
    assert(store.nominal_ah[0] == 50 && store.nominal_ah[1] == monitor_service::kUnavailableAh);
}
int main() {
    monitor::Config config; config.count=2;
    for(unsigned i=0;i<2;++i) { config.entries[i].address.bytes={2,0,0,0,0,uint8_t(i+1)}; std::strcpy(config.entries[i].alias,"Fixture"); }
    const auto *bytes=reinterpret_cast<const uint8_t *>(&config);
    disk["config"]={bytes,bytes+sizeof(config)};
    const auto registry=disk["config"];
    assert(monitor_service::initialize() && monitor_service::store.interval_minutes==5);
    for(const char *body: {"{}","{\"interval_minutes\":-1}","{\"interval_minutes\":61}","{\"interval_minutes\":1.5}","{\"interval_minutes\":true}","{\"interval_minutes\":\"5\"}"}) {
        assert(!std::strcmp(settings(body),"invalid_interval"));
    }
    assert(writes==0 && disk["config"]==registry);
    assert(!settings("{\"interval_minutes\":1}") && writes==1);
    assert(!settings("{\"interval_minutes\":1}") && writes==1); // Unchanged settings do not wear flash.
    assert(monitor_service::initialize() && monitor_service::store.interval_minutes==1);
    writable=false; assert(!std::strcmp(settings("{\"interval_minutes\":0}"),"settings_storage_failed"));
    assert(monitor_service::store.interval_minutes==1); writable=true;
    assert(!settings("{\"interval_minutes\":0}"));
    assert(monitor_service::initialize() && monitor_service::store.interval_minutes==0);
    now=5000; monitor_service::poll(); assert(!busy);
    assert(!settings("{\"interval_minutes\":1}"));
    busy=true; monitor_service::poll(); assert(!callback); // OTA/worker reservation suppresses scheduling.
    busy=false; monitor_service::poll(); assert(busy && callback);
    battery::Result failed; failed.error="response_timeout_or_disconnect";
    now=6000; busy=false; callback(failed,callback_context);
    monitor_service::poll(); assert(busy); // Unavailable first battery does not stop the next one.
    battery::Result good; good.has_sample=true; good.sample.soc_pct=75; good.sample.remaining_ah=75; good.sample.current_a=5;
    now=7000; busy=false; callback(good,callback_context);
    auto *snapshot=monitor_service::snapshot();
    const auto *first=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(snapshot,"batteries"),0);
    const auto *second=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(snapshot,"batteries"),1);
    assert(!std::strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(first,"last_check_result")),"error"));
    assert(cJSON_GetObjectItemCaseSensitive(first,"next_check_in_ms")->valueint==59000);
    assert(cJSON_GetObjectItemCaseSensitive(second,"next_check_in_ms")->valueint==60000);
    assert(cJSON_GetObjectItemCaseSensitive(snapshot,"stale_after_ms")->valueint==120000);
    assert(!cJSON_GetObjectItemCaseSensitive(second,"analytics")); // Never allocate history for overview cards.
    assert(!std::strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(first,"estimate_target")),"none"));
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(first,"estimate_hours")));
    assert(!std::strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(second,"estimate_target")),"full"));
    assert(cJSON_GetObjectItemCaseSensitive(second,"estimate_hours")->valuedouble==5);
    cJSON_Delete(snapshot);
    char battery_id[18]; monitor::identity(config.entries[1].address, battery_id, sizeof(battery_id));
    auto *details=monitor_service::detail(battery_id);
    auto *stats=cJSON_GetObjectItemCaseSensitive(details,"analytics");
    assert(cJSON_GetObjectItemCaseSensitive(stats,"estimate_hours")->valuedouble==5);
    assert(cJSON_GetObjectItemCaseSensitive(stats,"minimum_soc_pct")->valueint==75);
    assert(cJSON_GetObjectItemCaseSensitive(stats,"minimum_unix_ms")->valuedouble==1700000007000.0);
    assert(std::strlen(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(stats,"history"),"soc_hex")))==288);
    cJSON_Delete(details);
    now+=121000; snapshot=monitor_service::snapshot();
    second=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(snapshot,"batteries"),1);
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(second,"estimate_hours"))); // Stale readings cannot retain an ETA.
    cJSON_Delete(snapshot);
    char capacity_command[80]; std::snprintf(capacity_command,sizeof(capacity_command),"monitor capacity %s 50",battery_id);
    assert(monitor_service::command(capacity_command));
    assert(monitor_service::store.nominal_ah[1]==50);
    writable=false; std::snprintf(capacity_command,sizeof(capacity_command),"monitor capacity %s 75",battery_id);
    assert(monitor_service::command(capacity_command) && monitor_service::store.nominal_ah[1]==50); writable=true;
    const unsigned saved_writes=writes;
    assert(monitor_service::initialize() && !monitor_service::store.cache[1].valid && writes==saved_writes);
    assert(monitor_service::store.nominal_ah[1]==50 && monitor_service::store.analytics[1].minimum==analytics::kMissing);
    assert(disk["config"]==registry);
    optional_settings(config, good);
    disk["config"] = {1, 2, 3};
    assert(!monitor_service::initialize()); // A corrupt registry must still fail closed.
    assert(disk["config"].size() == 3);
    std::puts("PASS monitor service: settings validation, persistence and repair, registry isolation, Off, OTA reservation, background failures and diagnostics");
}
