#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "debug_log.h"

#define DEBUG_LOG_LINE_SIZE 384
#define LOG_CAPACITY 8192

static char history[LOG_CAPACITY];
static size_t head, used;
static SemaphoreHandle_t log_lock;
static vprintf_like_t s_previous_vprintf;

static int debug_log_vprintf(const char *format, va_list args)
{
    // Do not block a logging task or recurse if formatting itself emits a log.
    if (xSemaphoreTake(log_lock, 0) == pdTRUE) {
        char line[DEBUG_LOG_LINE_SIZE];
        va_list copy;
        va_copy(copy, args);
        int n = vsnprintf(line, sizeof(line), format, copy);
        va_end(copy);
        if (n > 0) {
            size_t len = (size_t)n < sizeof(line) ? (size_t)n : sizeof(line) - 1;
            size_t first = len < LOG_CAPACITY - head ? len : LOG_CAPACITY - head;
            memcpy(history + head, line, first);
            memcpy(history, line + first, len - first);
            head = (head + len) % LOG_CAPACITY;
            used = used + len > LOG_CAPACITY ? LOG_CAPACITY : used + len;
        }
        xSemaphoreGive(log_lock);
    }
    return s_previous_vprintf ? s_previous_vprintf(format, args) : vprintf(format, args);
}

size_t debug_log_snapshot(char *buffer, size_t capacity)
{
    xSemaphoreTake(log_lock, portMAX_DELAY);
    size_t len = used < capacity ? used : capacity;
    size_t start = (head + LOG_CAPACITY - len) % LOG_CAPACITY;
    size_t first = len < LOG_CAPACITY - start ? len : LOG_CAPACITY - start;
    memcpy(buffer, history + start, first);
    memcpy(buffer + first, history, len - first);
    xSemaphoreGive(log_lock);
    return len;
}

esp_err_t debug_log_init(void)
{
    log_lock = xSemaphoreCreateMutex();
    if (!log_lock) return ESP_ERR_NO_MEM;
    s_previous_vprintf = esp_log_set_vprintf(debug_log_vprintf);
    return ESP_OK;
}
