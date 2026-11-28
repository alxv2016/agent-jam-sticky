// The host tests' TLS server: net_server's functions over g_fake_server (net_server_fake.h). A test lists this file on its
// `// host-sources:` line in place of components/net_server.
#include "net_server_fake.h"

#include <cstdio>

namespace net_server {

esp_err_t start(const Config &config)
{
    if (g_fake_server.running) {
        return ESP_OK;
    }
    g_fake_server.running = true;
    ++g_fake_server.starts;
    g_fake_server.config = config;
    g_fake_server.hostname = config.hostname != nullptr ? config.hostname : "";
    g_fake_server.service = config.service != nullptr ? config.service : "";
    g_fake_server.port = config.port;
    g_fake_server.key_hex.clear();
    for (size_t i = 0; i < kAuthKeyBytes; ++i) {
        char hex[3];
        std::snprintf(hex, sizeof(hex), "%02x", config.auth_key[i]);
        g_fake_server.key_hex += hex;
    }
    g_fake_server.txt_key = config.txt_key != nullptr ? config.txt_key : "";
    g_fake_server.txt_value = config.txt_value != nullptr ? config.txt_value : "";
    return ESP_OK;
}

void stop()
{
    if (g_fake_server.running) {
        ++g_fake_server.stops;
    }
    g_fake_server.running = false;
    g_fake_server.session = false;
}

bool running() { return g_fake_server.running; }

bool session_up() { return g_fake_server.session; }

esp_err_t set_txt(const char *key, const char *value)
{
    if (!g_fake_server.running) {
        return ESP_ERR_INVALID_STATE;
    }
    g_fake_server.txt_key = key;
    g_fake_server.txt_value = value;
    return ESP_OK;
}

bool write_line(const char *line, size_t len)
{
    if (!g_fake_server.session || len > kMaxLine) {
        return false;
    }
    g_fake_server.written.emplace_back(line, len);
    return true;
}

}  // namespace net_server
