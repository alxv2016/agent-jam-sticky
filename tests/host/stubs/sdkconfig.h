// A stand-in for the build's sdkconfig.h, for the host tests: the options the hardware test and the deck read.
#pragma once
#define CONFIG_IDF_TARGET "esp32s3"
#define CONFIG_MBEDTLS_X509_CREATE_C 1  // the deck signs its own certificate, as sdkconfig.defaults sets it (net_server::kCanSign)
#define CONFIG_XTAL_FREQ 40              // the deck's light sleep runs the CPU down to the crystal's
#define CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ 240
