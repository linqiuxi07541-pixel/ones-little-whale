#pragma once
#define ESP_OK 0
#define ESP_ERR_NOT_FINISHED 0x10c
inline int test_gc_failures = 0;
inline int test_gc_calls = 0;
inline int esp_spiffs_info(const char*, size_t* total, size_t* used) {
    *total = 1048576;
    *used = 0;
    return ESP_OK;
}
inline int esp_spiffs_gc(const char*, size_t) {
    ++test_gc_calls;
    if (test_gc_failures > 0) {
        --test_gc_failures;
        return ESP_ERR_NOT_FINISHED;
    }
    return ESP_OK;
}
