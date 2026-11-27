#include "wifi_station/wifi_station.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"

namespace wifi_station {

namespace {

constexpr const char *kTag = "wifi_station";
// The most records a scan is read for: well past the networks a page offers.
constexpr uint16_t kMaxRecords = 24;

esp_netif_t *s_netif = nullptr;
EventFn s_listener = nullptr;
bool s_running = false;

Reason ReasonOf(uint8_t code)
{
    switch (code) {
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD: return Reason::kNotFound;
    case WIFI_REASON_AUTH_FAIL: return Reason::kAuthFailed;
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT: return Reason::kHandshake;
    case WIFI_REASON_ASSOC_LEAVE: return Reason::kLeft;
    default: return Reason::kOther;
    }
}

void OnEvent(void *, esp_event_base_t base, int32_t id, void *data)
{
    if (s_listener == nullptr) {
        return;
    }
    if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        s_listener(Event::kScanDone, Reason::kNone);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const auto *d = static_cast<const wifi_event_sta_disconnected_t *>(data);
        // The reason as a number only: never the network's name or anything it was given.
        ESP_LOGI(kTag, "left the network, reason %u", d != nullptr ? static_cast<unsigned>(d->reason) : 0u);
        s_listener(Event::kDisconnected, d != nullptr ? ReasonOf(d->reason) : Reason::kOther);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_listener(Event::kConnected, Reason::kNone);
    }
}

// An SSID the page can draw and the bridge can match: plain printable ASCII, no empty name (a hidden network).
bool Printable(const uint8_t *ssid)
{
    if (ssid[0] == '\0') {
        return false;
    }
    for (size_t i = 0; i < kNameChars && ssid[i] != '\0'; i++) {
        if (ssid[i] < 0x20 || ssid[i] > 0x7e) {
            return false;
        }
    }
    return true;
}

void FormatIp(char *out, size_t cap, const esp_ip4_addr_t &ip) { std::snprintf(out, cap, IPSTR, IP2STR(&ip)); }

}  // namespace

esp_err_t Init(const char *hostname, EventFn on_event)
{
    s_listener = on_event;
    // The Wi-Fi library names the network it joins at INFO, on the console the bridge reads: warnings only, so no log carries a
    // network's name (STICKY_AGENT_DECK §12).
    esp_log_level_set("wifi", ESP_LOG_WARN);
    ESP_RETURN_ON_ERROR(esp_netif_init(), kTag, "netif");
    const esp_err_t loop = esp_event_loop_create_default();
    if (loop != ESP_OK && loop != ESP_ERR_INVALID_STATE) { // INVALID_STATE: another made it already
        return loop;
    }
    s_netif = esp_netif_create_default_wifi_sta();
    ESP_RETURN_ON_FALSE(s_netif != nullptr, ESP_ERR_NO_MEM, kTag, "sta netif");
    if (hostname != nullptr) {
        esp_netif_set_hostname(s_netif, hostname);
    }
    const wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), kTag, "wifi init");
    // The caller keeps the network: nothing of it in the radio's own NVS.
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), kTag, "storage");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), kTag, "sta mode");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, OnEvent, nullptr), kTag, "wifi events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, OnEvent, nullptr), kTag, "ip events");
    return ESP_OK;
}

esp_err_t Start()
{
    if (s_running) {
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(esp_wifi_start(), kTag, "start");
    s_running = true;
    return ESP_OK;
}

esp_err_t Stop()
{
    if (!s_running) {
        return ESP_OK;
    }
    s_running = false;
    return esp_wifi_stop();
}

bool Started() { return s_running; }

esp_err_t Scan()
{
    ESP_RETURN_ON_FALSE(s_running, ESP_ERR_INVALID_STATE, kTag, "the radio is off");
    const wifi_scan_config_t config = {};
    return esp_wifi_scan_start(&config, false);
}

size_t ScanResults(Network *out, size_t cap)
{
    uint16_t count = kMaxRecords;
    std::unique_ptr<wifi_ap_record_t[]> records(new (std::nothrow) wifi_ap_record_t[kMaxRecords]);
    if (!records) {
        esp_wifi_clear_ap_list();
        return 0;
    }
    if (esp_wifi_scan_get_ap_records(&count, records.get()) != ESP_OK) {
        return 0;
    }
    // The driver's records come strongest first: the first of a name is its strongest.
    size_t n = 0;
    for (uint16_t i = 0; i < count && n < cap; i++) {
        const wifi_ap_record_t &r = records[i];
        if (!Printable(r.ssid)) {
            continue;
        }
        const char *name = reinterpret_cast<const char *>(r.ssid);
        const bool seen = std::any_of(out, out + n, [&](const Network &k) { return std::strcmp(k.name, name) == 0; });
        if (seen) {
            continue;
        }
        std::snprintf(out[n].name, sizeof(out[n].name), "%.*s", static_cast<int>(kNameChars), name);
        out[n].rssi = r.rssi;
        out[n].secure = r.authmode != WIFI_AUTH_OPEN && r.authmode != WIFI_AUTH_OWE;
        n++;
    }
    return n;
}

esp_err_t Connect(const char *name, const char *password)
{
    ESP_RETURN_ON_FALSE(s_running, ESP_ERR_INVALID_STATE, kTag, "the radio is off");
    wifi_config_t config = {};
    // An SSID or a password may fill its field with no terminator, as the driver allows: copied by length.
    std::memcpy(config.sta.ssid, name, strnlen(name, sizeof(config.sta.ssid)));
    std::memcpy(config.sta.password, password, strnlen(password, sizeof(config.sta.password)));
    config.sta.threshold.authmode = password[0] == '\0' ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK;
    config.sta.pmf_cfg.capable = true;
    esp_wifi_disconnect();
    const esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
    volatile uint8_t *wipe = reinterpret_cast<volatile uint8_t *>(&config); // the password off the stack
    for (size_t i = 0; i < sizeof(config); i++) {
        wipe[i] = 0;
    }
    ESP_RETURN_ON_ERROR(err, kTag, "config");
    return esp_wifi_connect();
}

esp_err_t Retry()
{
    ESP_RETURN_ON_FALSE(s_running, ESP_ERR_INVALID_STATE, kTag, "the radio is off");
    return esp_wifi_connect();
}

void CancelScan()
{
    if (s_running) {
        esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
    }
}

esp_err_t Disconnect() { return s_running ? esp_wifi_disconnect() : ESP_OK; }

bool GetInfo(Info *out)
{
    *out = {};
    esp_netif_ip_info_t ip = {};
    if (s_netif == nullptr || esp_netif_get_ip_info(s_netif, &ip) != ESP_OK || ip.ip.addr == 0) {
        return false;
    }
    FormatIp(out->address, sizeof(out->address), ip.ip);
    FormatIp(out->router, sizeof(out->router), ip.gw);
    FormatIp(out->subnet, sizeof(out->subnet), ip.netmask);
    uint8_t mac[6] = {};
    if (esp_wifi_get_mac(WIFI_IF_STA, mac) == ESP_OK) {
        std::snprintf(out->mac, sizeof(out->mac), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4],
                      mac[5]);
    }
    wifi_ap_record_t ap = {};
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        out->rssi = ap.rssi;
    }
    return true;
}

}  // namespace wifi_station
