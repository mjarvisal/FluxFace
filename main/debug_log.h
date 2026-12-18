#ifndef MAIN_DEBUG_LOG_H_
#define MAIN_DEBUG_LOG_H_

#include "esp_err.h"

#include <stddef.h>

/* Recent diagnostics are volatile; copying does not hold a lock during HTTP I/O. */
esp_err_t debug_log_init(void);
size_t debug_log_snapshot(char *buffer, size_t capacity);

#endif /* MAIN_DEBUG_LOG_H_ */
