#pragma once

#if defined(ESP32) && defined(__cplusplus)
#include <esp_idf_version.h>
#include <esp_partition.h>

#if ESP_IDF_VERSION_MAJOR < 5
// ESP-IDF 4.4 does not define the LittleFS partition subtype.
static constexpr esp_partition_subtype_t ESP_PARTITION_SUBTYPE_DATA_LITTLEFS =
    static_cast<esp_partition_subtype_t>(0x83);
#endif
#endif
