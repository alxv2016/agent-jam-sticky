# net_server is the deck on the network: its TLS identity, its name on mDNS and a TLS server for the bridge (STICKY_AGENT_DECK §12.7).
# Generic — no board, no app; the agent deck's Wi-Fi starts and stops it. Nothing from ESP-IDF appears in its header but esp_err, so
# the rest is private.
idf_component_register(SRCS "net_server.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common
                       PRIV_REQUIRES esp-tls mbedtls esp_netif esp_pm lwip nvs_flash esp_timer espressif__mdns)
