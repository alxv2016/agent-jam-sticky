# wifi_station is the radio as a Wi-Fi station on 2.4 GHz: a scan, one network joined and left, and what the network gave the
# deck. Generic — no board, no screen: the agent deck's Wi-Fi drives it (STICKY_AGENT_DECK §12). Ported from the agent deck's
# wifi_station.
idf_component_register(SRCS "wifi_station.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common
                       PRIV_REQUIRES esp_wifi esp_netif esp_event log)
