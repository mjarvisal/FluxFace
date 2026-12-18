#pragma once

#include <stddef.h>

typedef struct {
    const char *path;
    const char *mime;
    const unsigned char *data;
    size_t size;
} web_asset_t;

extern const web_asset_t web_assets[];
extern const unsigned char default_config[];
extern const size_t default_config_size;
