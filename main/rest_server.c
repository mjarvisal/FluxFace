/*
 * SPDX-FileCopyrightText: 2010-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include <string.h>
#include <stdbool.h>
#include <fcntl.h>
#include "esp_http_server.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_wifi.h"
#include "esp_chip_info.h"
#include "esp_random.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_vfs.h"
#include "cJSON.h"
#include "wifi.h"
#include "config.h"
#include "prices.h"
#include "ota.h"
#include "mutex.h"
#include "debug_log.h"
#include "web_assets.h"
#include <unistd.h>

static const char *TAG = "esp-rest";

#define FILE_PATH_MAX (ESP_VFS_PATH_MAX + 128)
#define SCRATCH_BUFSIZE (10240)

typedef struct rest_server_context {
    char base_path[ESP_VFS_PATH_MAX + 1];
    char scratch[SCRATCH_BUFSIZE];
} rest_server_context_t;

/* Only mutable JSON is served from LittleFS. Ignore obsolete UI files left
 * there by older firmware, so an OTA rollback can still use them. */
static esp_err_t rest_common_get_handler(httpd_req_t *req)
{
    rest_server_context_t *ctx = req->user_ctx;
    char path[FILE_PATH_MAX];
    size_t length = strcspn(req->uri, "?#");
    if (length >= sizeof(path)) return httpd_resp_send_404(req);
    memcpy(path, req->uri, length);
    path[length] = 0;
    if (strcmp(path, "/") == 0) strcpy(path, "/index.html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    for (const web_asset_t *asset = web_assets; asset->path; ++asset) {
        if (strcmp(path, asset->path) != 0) continue;
        httpd_resp_set_type(req, asset->mime);
        httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
        return httpd_resp_send(req, (const char *)asset->data, asset->size);
    }
    if (strcmp(path, "/debug.log") == 0) {
        httpd_resp_set_type(req, "text/plain");
        size_t size = debug_log_snapshot(ctx->scratch, sizeof(ctx->scratch));
        return httpd_resp_send(req, ctx->scratch, size);
    }
    if (strcmp(path, "/config.json") != 0 && strcmp(path, "/prices.json") != 0)
        return httpd_resp_send_404(req);

    char filepath[FILE_PATH_MAX];
    strlcpy(filepath, ctx->base_path, sizeof(filepath));
    strlcat(filepath, path, sizeof(filepath));
    mutex_lock(MUTEX_TYPE_FILE);
    int fd = open(filepath, O_RDONLY);
    if (fd < 0) {
        mutex_unlock(MUTEX_TYPE_FILE);
        return httpd_resp_send_404(req);
    }
    httpd_resp_set_type(req, "application/json");
    ssize_t count;
    while ((count = read(fd, ctx->scratch, sizeof(ctx->scratch))) > 0) {
        if (httpd_resp_send_chunk(req, ctx->scratch, count) != ESP_OK) break;
    }
    close(fd);
    mutex_unlock(MUTEX_TYPE_FILE);
    return count == 0 ? httpd_resp_send_chunk(req, NULL, 0) : ESP_FAIL;
}
/* Settings handler */
static esp_err_t settings_post_handler(httpd_req_t *req)
{
    int total_len = req->content_len;
    int cur_len = 0;
    char *buf = ((rest_server_context_t *)(req->user_ctx))->scratch;
    if (req->content_len >= CONFIGBUFLEN || req->content_len >= SCRATCH_BUFSIZE) {
        /* Respond with 500 Internal Server Error */
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "content too long");
        return ESP_FAIL;
    }
    while (cur_len < total_len) {
        int received = httpd_req_recv(req, buf + cur_len, total_len - cur_len);
        if (received <= 0) {
            /* Respond with 500 Internal Server Error */
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to update settings");
            return ESP_FAIL;
        }
        cur_len += received;
    }
    buf[total_len] = '\0';

    // Use POSIX and C standard library functions to work with files.
    // First create a file.
    ESP_LOGI(TAG, "Opening file");
    mutex_lock(MUTEX_TYPE_FILE);
    FILE *f = fopen("/www/config.json", "w");
    if (f == NULL)
    {
            mutex_unlock(MUTEX_TYPE_FILE);
            ESP_LOGE(TAG, "Failed to open file for writing");
            return ESP_FAIL;
    }
    bool written = fwrite(buf, total_len, 1, f) == 1;
    if (fclose(f) != 0) written = false;
    mutex_unlock(MUTEX_TYPE_FILE);
    if (!written || CONFIG_read_config_file() != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Settings update failed");
    }
    httpd_resp_sendstr(req, "Settings updated successfully");
    return ESP_OK;
}

/* Reboot handler */
static esp_err_t reboot_handler(httpd_req_t *req)
{
    httpd_resp_sendstr(req, "Rebooting system");
    ESP_LOGI(TAG, "Rebooting system");
    esp_restart();
    return ESP_OK;
}

static const char *ota_state_to_string(ota_state_t state)
{
    switch (state) {
        case OTA_STATE_CHECKING:    return "checking";
        case OTA_STATE_DOWNLOADING: return "downloading";
        case OTA_STATE_SUCCESS:     return "success";
        case OTA_STATE_ERROR:       return "error";
        case OTA_STATE_IDLE:
        default:                    return "idle";
    }
}

/* Reads the remote firmware header and reports whether an update is available. */
static esp_err_t ota_check_handler(httpd_req_t *req)
{
    ota_check_result_t result;
    ota_check_update(&result);

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No memory");
        return ESP_FAIL;
    }
    cJSON_AddStringToObject(root, "current", result.current);
    cJSON_AddStringToObject(root, "remote", result.remote);
    cJSON_AddBoolToObject(root, "available", result.available);
    cJSON_AddStringToObject(root, "error", result.error);

    char *json = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json != NULL ? json : "{}");

    free(json);
    cJSON_Delete(root);
    return ESP_OK;
}

/* Starts the download + flash of the new firmware. */
static esp_err_t ota_update_handler(httpd_req_t *req)
{
    esp_err_t err = ota_start_update();
    httpd_resp_set_type(req, "application/json");
    if (err == ESP_ERR_INVALID_STATE) {
        httpd_resp_sendstr(req, "{\"started\":false,\"error\":\"An update is already in progress\"}");
    } else if (err == ESP_ERR_WIFI_NOT_CONNECT) {
        httpd_resp_sendstr(req, "{\"started\":false,\"error\":\"Wi-Fi is not connected\"}");
    } else if (err != ESP_OK) {
        httpd_resp_sendstr(req, "{\"started\":false,\"error\":\"Could not start the update\"}");
    } else {
        httpd_resp_sendstr(req, "{\"started\":true}");
    }
    return ESP_OK;
}

/* Local inspection only. Recovery must also work without Internet access. */
static esp_err_t ota_backup_handler(httpd_req_t *req)
{
    ota_backup_t backup;
    esp_err_t err = ota_get_backup(&backup);
    cJSON *root = cJSON_CreateObject();
    if (!root) return httpd_resp_send_500(req);
    cJSON_AddStringToObject(root, "current", esp_app_get_description()->version);
    if (err == ESP_OK) {
        cJSON_AddStringToObject(root, "version", backup.version);
        cJSON_AddStringToObject(root, "id", backup.id);
    } else {
        cJSON_AddStringToObject(root, "error", err == ESP_ERR_INVALID_STATE
            ? "Firmware update in progress." : "No valid backup firmware is available.");
    }
    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json) return httpd_resp_send_500(req);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_type(req, "application/json");
    err = httpd_resp_sendstr(req, json);
    free(json);
    return err;
}

static esp_err_t ota_rollback_handler(httpd_req_t *req)
{
    char id[OTA_BACKUP_ID_LEN + 1];
    if (httpd_req_get_hdr_value_str(req, "X-Backup-ID", id, sizeof(id)) != ESP_OK ||
        strlen(id) != sizeof(id) - 1) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing or invalid backup ID");
    }
    esp_err_t err = ota_select_backup(id);
    if (err == ESP_ERR_INVALID_STATE || err == ESP_ERR_NOT_FOUND) {
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_sendstr(req, "Firmware is busy or the backup has changed.");
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Backup selection failed: %s", esp_err_to_name(err));
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Could not select backup");
    }
    httpd_resp_sendstr(req, "Rebooting into backup firmware");
    vTaskDelay(pdMS_TO_TICKS(1000));
    esp_restart();
    return ESP_OK;
}

/* Reports the progress of an in-flight OTA update for the UI to poll. */
static esp_err_t ota_status_handler(httpd_req_t *req)
{
    ota_state_t state;
    int progress;
    char message[96];
    ota_get_status(&state, &progress, message, sizeof(message));

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No memory");
        return ESP_FAIL;
    }
    cJSON_AddStringToObject(root, "state", ota_state_to_string(state));
    cJSON_AddNumberToObject(root, "progress", progress);
    cJSON_AddStringToObject(root, "message", message);

    char *json = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json != NULL ? json : "{}");

    free(json);
    cJSON_Delete(root);
    return ESP_OK;
}

/* Settings handler */
static esp_err_t init_wifi_handler(httpd_req_t *req)
{
    // Use POSIX and C standard library functions to work with files.
    // First create a file.
    ESP_LOGI(TAG, "Reinitializing wifi");
    esp_err_t err = init_wifi();
    if (err != ESP_OK)
    {
            ESP_LOGE(TAG, "Failed to reinitialize wifi");
            err = ESP_FAIL;
    }
    else
    {
        httpd_resp_sendstr(req, "Wifi reinitialization ok");
        ESP_LOGI(TAG, "Wifi reinitialization ok");
    }
    return err;
}

esp_err_t start_rest_server(const char *base_path)
{
    esp_err_t ret = ESP_OK;
    ESP_RETURN_ON_FALSE(base_path && strlen(base_path) < ESP_VFS_PATH_MAX, ESP_ERR_INVALID_ARG, TAG, "Invalid base path");
    rest_server_context_t *rest_context = calloc(1, sizeof(rest_server_context_t));
    ESP_RETURN_ON_FALSE(rest_context, ESP_ERR_NO_MEM, TAG, "No memory for rest context");
    strlcpy(rest_context->base_path, base_path, sizeof(rest_context->base_path));

    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.max_uri_handlers = 12;
    config.lru_purge_enable = true;
    /* The /api/ota/check handler performs a TLS handshake (esp_https_ota_begin)
     * directly in the server task, which needs far more stack than the httpd
     * default (~4 KB). Enlarge it to avoid a stack overflow. */
    config.stack_size = 10240;

    ESP_LOGI(TAG, "Starting HTTP Server");
    ESP_GOTO_ON_ERROR(httpd_start(&server, &config), err, TAG, "Failed to start http server");

    /* URI handler for reinitializing wifi */
    httpd_uri_t wifi_reinit_get_uri = {
        .uri = "/api/wifi",
        .method = HTTP_GET,
        .handler = init_wifi_handler,
        .user_ctx = rest_context
    };
    httpd_register_uri_handler(server, &wifi_reinit_get_uri);

    /* URI handler for reboot */
    httpd_uri_t reboot_get_uri = {
        .uri = "/api/reboot",
        .method = HTTP_GET,
        .handler = reboot_handler,
        .user_ctx = rest_context
    };
    httpd_register_uri_handler(server, &reboot_get_uri);

    /* URI handler for settings */
    httpd_uri_t settings_post_uri = {
        .uri = "/api/settings",
        .method = HTTP_POST,
        .handler = settings_post_handler,
        .user_ctx = rest_context
    };
    httpd_register_uri_handler(server, &settings_post_uri);

    /* URI handler for checking whether a firmware update is available */
    httpd_uri_t ota_check_get_uri = {
        .uri = "/api/ota/check",
        .method = HTTP_GET,
        .handler = ota_check_handler,
        .user_ctx = rest_context
    };
    httpd_register_uri_handler(server, &ota_check_get_uri);

    /* URI handler for starting a firmware update */
    httpd_uri_t ota_update_post_uri = {
        .uri = "/api/ota/update",
        .method = HTTP_POST,
        .handler = ota_update_handler,
        .user_ctx = rest_context
    };
    httpd_register_uri_handler(server, &ota_update_post_uri);

    /* URI handler for polling firmware update progress */
    httpd_uri_t ota_status_get_uri = {
        .uri = "/api/ota/status",
        .method = HTTP_GET,
        .handler = ota_status_handler,
        .user_ctx = rest_context
    };
    httpd_register_uri_handler(server, &ota_status_get_uri);

    httpd_uri_t backup_uri = {
        .uri = "/api/ota/rollback",
        .method = HTTP_GET,
        .handler = ota_backup_handler,
    };
    ESP_GOTO_ON_ERROR(httpd_register_uri_handler(server, &backup_uri), err, TAG, "Backup query registration failed");
    backup_uri.method = HTTP_POST;
    backup_uri.handler = ota_rollback_handler;
    ESP_GOTO_ON_ERROR(httpd_register_uri_handler(server, &backup_uri), err, TAG, "Rollback registration failed");

    /* URI handler for getting web server files */
    httpd_uri_t common_get_uri = {
        .uri = "/*",
        .method = HTTP_GET,
        .handler = rest_common_get_handler,
        .user_ctx = rest_context
    };
    ESP_GOTO_ON_ERROR(httpd_register_uri_handler(server, &common_get_uri), err, TAG, "Web handler registration failed");

    return ESP_OK;
err:
    if (server) httpd_stop(server);
    if (rest_context) {
        free(rest_context);
    }
    return ret;
}
