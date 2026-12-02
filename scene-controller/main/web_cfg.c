#include "web_cfg.h"

#include <string.h>
#include <stdio.h>
#include "esp_log.h"
#include "esp_http_server.h"
#include "cJSON.h"
#include "mbedtls/base64.h"

#include "app_config.h"
#include "app_cfg.h"
#include "net_mgr.h"
#include "scene_ctrl.h"
#include "ui_scene.h"
#include "web_page.h"

static const char *TAG = "web";

static httpd_handle_t s_server;

// HTTP Basic auth: any user name, password = the 6-digit web_pass.
static bool check_auth(httpd_req_t *req)
{
    char auth[96];
    if (httpd_req_get_hdr_value_str(req, "Authorization", auth, sizeof(auth)) != ESP_OK) {
        return false;
    }
    if (strncmp(auth, "Basic ", 6) != 0) {
        return false;
    }
    unsigned char decoded[64];
    size_t olen = 0;
    if (mbedtls_base64_decode(decoded, sizeof(decoded) - 1, &olen,
                             (const unsigned char *)auth + 6, strlen(auth + 6)) != 0) {
        return false;
    }
    decoded[olen] = 0;
    char *colon = strchr((char *)decoded, ':');
    if (!colon) {
        return false;
    }
    return strcmp(colon + 1, app_cfg_get()->web_pass) == 0;
}

static esp_err_t send_401(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"SceneKnob\"");
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    static char msg401[] = "401 - need password";
    httpd_resp_send(req, msg401, HTTPD_RESP_USE_STRLEN);
    return ESP_FAIL;
}

#define REQUIRE_AUTH(req) do { if (!check_auth(req)) return send_401(req); } while (0)

static esp_err_t root_get(httpd_req_t *req)
{
    REQUIRE_AUTH(req);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, WEB_PAGE_HTML, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t api_status_get(httpd_req_t *req)
{
    REQUIRE_AUTH(req);
    net_status_t st;
    net_mgr_get_status(&st);
    const app_cfg_t *c = app_cfg_get();

    // build JSON on the stack; format literals are DRAM arrays (see app_cfg.c note)
    static char fmt[] = "{\"wifi_ssid\":\"%s\",\"wifi\":%d,\"ip\":\"%s\",\"rssi\":%d,"
                        "\"mqtt\":%d,\"mqtt_host\":\"%s\",\"mqtt_port\":%d,\"mqtt_user\":\"%s\","
                        "\"scene\":\"%s\",\"ui_dx\":%d,\"ui_dy\":%d}";
    char out[416];
    snprintf(out, sizeof(out), fmt, c->wifi_ssid, (int)st.wifi, st.ip, (int)st.rssi,
             (int)st.mqtt, c->mqtt_host, (int)c->mqtt_port, c->mqtt_user,
             scene_current()->id, (int)c->ui_dx, (int)c->ui_dy);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, out, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t api_config_post(httpd_req_t *req)
{
    REQUIRE_AUTH(req);
    char body[512];
    int total = req->content_len;
    if (total <= 0 || total >= (int)sizeof(body)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body");
        return ESP_FAIL;
    }
    int received = 0;
    while (received < total) {
        int r = httpd_req_recv(req, body + received, total - received);
        if (r <= 0) {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "read failed");
            return ESP_FAIL;
        }
        received += r;
    }
    body[received] = 0;

    cJSON *root = cJSON_Parse(body);
    if (!root) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad json");
        return ESP_FAIL;
    }

    static char ok_resp[] = "{\"ok\":true}";
    static char nok_resp[] = "{\"ok\":false}";

    cJSON *j_ssid = cJSON_GetObjectItem(root, "wifi_ssid");
    cJSON *j_pass = cJSON_GetObjectItem(root, "wifi_pass");
    cJSON *j_host = cJSON_GetObjectItem(root, "mqtt_host");
    cJSON *j_port = cJSON_GetObjectItem(root, "mqtt_port");
    cJSON *j_user = cJSON_GetObjectItem(root, "mqtt_user");
    cJSON *j_mpass = cJSON_GetObjectItem(root, "mqtt_pass");
    cJSON *j_dx = cJSON_GetObjectItem(root, "ui_dx");
    cJSON *j_dy = cJSON_GetObjectItem(root, "ui_dy");

    bool wifi_changed = false;
    bool mqtt_changed = false;
    bool offset_changed = false;

    if (cJSON_IsString(j_ssid) && j_ssid->valuestring[0]) {
        const char *pass = (cJSON_IsString(j_pass) && j_pass->valuestring[0])
                               ? j_pass->valuestring : app_cfg_get()->wifi_pass;
        // if the SSID is new, an empty password means an open network
        if (cJSON_IsString(j_pass) && j_pass->valuestring[0] == 0 &&
            strcmp(j_ssid->valuestring, app_cfg_get()->wifi_ssid) != 0) {
            pass = "";
        }
        app_cfg_set_wifi(j_ssid->valuestring, pass);
        wifi_changed = true;
    }

    {
        const char *host = (cJSON_IsString(j_host) && j_host->valuestring[0]) ? j_host->valuestring : NULL;
        int32_t port = cJSON_IsNumber(j_port) ? j_port->valueint : 0;
        const char *user = cJSON_IsString(j_user) ? j_user->valuestring : NULL;
        const char *mpass = (cJSON_IsString(j_mpass) && j_mpass->valuestring[0]) ? j_mpass->valuestring : NULL;
        if (host || port || user) {
            app_cfg_set_mqtt(host, port, user, mpass);
            mqtt_changed = true;
        }
    }

    if (cJSON_IsNumber(j_dx) || cJSON_IsNumber(j_dy)) {
        int32_t dx = cJSON_IsNumber(j_dx) ? j_dx->valueint : app_cfg_get()->ui_dx;
        int32_t dy = cJSON_IsNumber(j_dy) ? j_dy->valueint : app_cfg_get()->ui_dy;
        if (dx < -200) dx = -200;
        if (dx > 200) dx = 200;
        if (dy < -200) dy = -200;
        if (dy > 200) dy = 200;
        app_cfg_set_ui_offset(dx, dy);
        ui_scene_req_offset(dx, dy);
        offset_changed = true;
    }

    cJSON_Delete(root);

    if (wifi_changed) {
        net_mgr_apply_wifi();
    }
    if (mqtt_changed) {
        net_mgr_apply_mqtt();
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, (wifi_changed || mqtt_changed || offset_changed) ? ok_resp : nok_resp, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t api_scene_post(httpd_req_t *req)
{
    REQUIRE_AUTH(req);
    char body[128];
    int total = req->content_len;
    if (total <= 0 || total >= (int)sizeof(body)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body");
        return ESP_FAIL;
    }
    int received = 0;
    while (received < total) {
        int r = httpd_req_recv(req, body + received, total - received);
        if (r <= 0) {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "read failed");
            return ESP_FAIL;
        }
        received += r;
    }
    body[received] = 0;

    cJSON *root = cJSON_Parse(body);
    cJSON *j_scene = root ? cJSON_GetObjectItem(root, "scene") : NULL;
    static char ok_resp[] = "{\"ok\":true}";
    static char nok_resp[] = "{\"ok\":false}";
    bool ok = false;
    if (cJSON_IsString(j_scene)) {
        int idx = scene_find(j_scene->valuestring);
        if (idx >= 0) {
            scene_trigger(idx);
            ok = true;
        }
    }
    cJSON_Delete(root);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, ok ? ok_resp : nok_resp, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

void web_cfg_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.max_uri_handlers = 8;
    config.lru_purge_enable = true;

    if (httpd_start(&s_server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "httpd start failed");
        return;
    }

    static const httpd_uri_t uri_root = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = root_get,
    };
    static const httpd_uri_t uri_status = {
        .uri = "/api/status",
        .method = HTTP_GET,
        .handler = api_status_get,
    };
    static const httpd_uri_t uri_config = {
        .uri = "/api/config",
        .method = HTTP_POST,
        .handler = api_config_post,
    };
    static const httpd_uri_t uri_scene = {
        .uri = "/api/scene",
        .method = HTTP_POST,
        .handler = api_scene_post,
    };

    httpd_register_uri_handler(s_server, &uri_root);
    httpd_register_uri_handler(s_server, &uri_status);
    httpd_register_uri_handler(s_server, &uri_config);
    httpd_register_uri_handler(s_server, &uri_scene);

    ESP_LOGI(TAG, "web config server on port 80");
}
