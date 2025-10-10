#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "esp_bt.h"
#include "esp_bt_main.h" 
#include "esp_gap_ble_api.h"
#include "esp_gatts_api.h"
#include "esp_gatt_common_api.h"
#include "esp_log.h"

static const char *TAG = "BLE_APP";

#define DEVICE_NAME            "ESP32_TEST"
#define SERVICE_UUID           0x00FF
#define CHAR_UUID              0xFF01
#define GATTS_NUM_HANDLE       4

static uint16_t conn_id = 0xFFFF;
static uint16_t gatts_if_global = ESP_GATT_IF_NONE;
static uint16_t service_handle = 0;
static uint16_t char_handle = 0;
static uint16_t descr_handle = 0;
static bool notify_enabled = false;
static uint8_t char_value[50] = "Hello ESP32";

static esp_ble_adv_params_t adv_params = {
    .adv_int_min       = 0x20,
    .adv_int_max       = 0x40,
    .adv_type          = ADV_TYPE_IND,
    .own_addr_type     = BLE_ADDR_TYPE_PUBLIC,
    .channel_map       = ADV_CHNL_ALL,
    .adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY,
};

static void gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT:
        ESP_LOGI(TAG, "✓ Advertising data set complete");
        esp_ble_gap_start_advertising(&adv_params);
        break;

    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
        if (param->adv_start_cmpl.status == ESP_BT_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "✓✓✓ ADVERTISING STARTED - Device visible as '%s' ✓✓✓", DEVICE_NAME);
        } else {
            ESP_LOGE(TAG, "✗ Advertising start FAILED, status: %d", param->adv_start_cmpl.status);
        }
        break;

    case ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT:
        ESP_LOGI(TAG, "Advertising stopped");
        break;

    default:
        break;
    }
}

static void gatts_event_handler(esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if, 
                                esp_ble_gatts_cb_param_t *param)
{
    switch (event) {
    case ESP_GATTS_REG_EVT:
        ESP_LOGI(TAG, "GATT server registered, status: %d", param->reg.status);
        gatts_if_global = gatts_if;
        esp_ble_gap_set_device_name(DEVICE_NAME);
        
        esp_ble_adv_data_t adv_data = {
            .set_scan_rsp        = false,
            .include_name        = true,
            .include_txpower     = false,
            .min_interval        = 0x0006,
            .max_interval        = 0x0010,
            .appearance          = 0x00,
            .manufacturer_len    = 0,
            .p_manufacturer_data = NULL,
            .service_data_len    = 0,
            .p_service_data      = NULL,
            .service_uuid_len    = 0,
            .p_service_uuid      = NULL,
            .flag = (ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT),
        };
        
        esp_ble_gap_config_adv_data(&adv_data);

        esp_gatt_srvc_id_t service_id = {
            .is_primary = true,
            .id.inst_id = 0x00,
            .id.uuid.len = ESP_UUID_LEN_16,
            .id.uuid.uuid.uuid16 = SERVICE_UUID,
        };
        esp_ble_gatts_create_service(gatts_if, &service_id, GATTS_NUM_HANDLE);
        break;

    case ESP_GATTS_CREATE_EVT:
        ESP_LOGI(TAG, "Service created, status: %d, handle: %d", 
                 param->create.status, param->create.service_handle);
        service_handle = param->create.service_handle;
        
        esp_ble_gatts_start_service(service_handle);

        esp_bt_uuid_t char_uuid = {
            .len = ESP_UUID_LEN_16,
            .uuid.uuid16 = CHAR_UUID,
        };
        
        esp_gatt_char_prop_t prop = ESP_GATT_CHAR_PROP_BIT_READ | 
                                     ESP_GATT_CHAR_PROP_BIT_NOTIFY;
        
        esp_ble_gatts_add_char(service_handle, &char_uuid, 
                               ESP_GATT_PERM_READ,
                               prop, NULL, NULL);
        break;

    case ESP_GATTS_ADD_CHAR_EVT:
        ESP_LOGI(TAG, "Characteristic added, status: %d, handle: %d", 
                 param->add_char.status, param->add_char.attr_handle);
        char_handle = param->add_char.attr_handle;

        esp_bt_uuid_t descr_uuid = {
            .len = ESP_UUID_LEN_16,
            .uuid.uuid16 = ESP_GATT_UUID_CHAR_CLIENT_CONFIG,
        };
        
        esp_ble_gatts_add_char_descr(service_handle, &descr_uuid,
                                     ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
                                     NULL, NULL);
        break;

    case ESP_GATTS_ADD_CHAR_DESCR_EVT:
        ESP_LOGI(TAG, "Descriptor added, status: %d, handle: %d", 
                 param->add_char_descr.status, param->add_char_descr.attr_handle);
        descr_handle = param->add_char_descr.attr_handle;
        ESP_LOGI(TAG, "Setup complete - Char: %d, Descr: %d", char_handle, descr_handle);
        break;

    case ESP_GATTS_CONNECT_EVT:
        ESP_LOGI(TAG, "✓✓✓ CLIENT CONNECTED ✓✓✓");
        ESP_LOGI(TAG, "Connection ID: %d", param->connect.conn_id);
        ESP_LOGI(TAG, "Remote address: "ESP_BD_ADDR_STR"", ESP_BD_ADDR_HEX(param->connect.remote_bda));
        conn_id = param->connect.conn_id;
        notify_enabled = false;
        break;

    case ESP_GATTS_DISCONNECT_EVT:
        ESP_LOGI(TAG, "Client disconnected, reason: 0x%x", param->disconnect.reason);
        conn_id = 0xFFFF;
        notify_enabled = false;
        ESP_LOGI(TAG, "Restarting advertising...");
        esp_ble_gap_start_advertising(&adv_params);
        break;

    case ESP_GATTS_WRITE_EVT:
        ESP_LOGI(TAG, "Write event, handle: %d, len: %d", param->write.handle, param->write.len);
        
        if (param->write.handle == descr_handle && param->write.len == 2) {
            uint16_t value = param->write.value[1] << 8 | param->write.value[0];
            ESP_LOGI(TAG, "CCCD write, value: 0x%04x", value);
            
            if (value == 0x0001) {
                ESP_LOGI(TAG, "✓✓✓ NOTIFICATIONS ENABLED ✓✓✓");
                notify_enabled = true;
            } else if (value == 0x0002) {
                ESP_LOGI(TAG, "✓✓✓ INDICATIONS ENABLED ✓✓✓");
                notify_enabled = true;
            } else {
                ESP_LOGI(TAG, "Notifications/Indications DISABLED");
                notify_enabled = false;
            }
        }
        
        if (param->write.need_rsp) {
            esp_ble_gatts_send_response(gatts_if, param->write.conn_id,
                                       param->write.trans_id, ESP_GATT_OK, NULL);
        }
        break;

    case ESP_GATTS_READ_EVT:
        ESP_LOGI(TAG, "Read event, handle: %d", param->read.handle);
        esp_gatt_rsp_t rsp;
        memset(&rsp, 0, sizeof(esp_gatt_rsp_t));
        rsp.attr_value.handle = param->read.handle;
        rsp.attr_value.len = strlen((char*)char_value);
        memcpy(rsp.attr_value.value, char_value, rsp.attr_value.len);
        esp_ble_gatts_send_response(gatts_if, param->read.conn_id,
                                   param->read.trans_id, ESP_GATT_OK, &rsp);
        break;

    case ESP_GATTS_MTU_EVT:
        ESP_LOGI(TAG, "MTU exchanged: %d", param->mtu.mtu);
        break;

    default:
        ESP_LOGI(TAG, "Unhandled event: %d", event);
        break;
    }
}

void app_main(void)
{
    esp_err_t ret;

    ESP_LOGI(TAG, "    ESP32 BLE Server Starting...");

    ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGI(TAG, "Erasing NVS flash...");
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    ESP_LOGI(TAG, "✓ NVS initialized");

    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT));
    ESP_LOGI(TAG, "✓ Classic BT memory released");

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ret = esp_bt_controller_init(&bt_cfg);
    if (ret) {
        ESP_LOGE(TAG, "✗ BT controller init failed: %s", esp_err_to_name(ret));
        return;
    }
    ESP_LOGI(TAG, "✓ BT controller initialized");

    ret = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    if (ret) {
        ESP_LOGE(TAG, "✗ BT controller enable failed: %s", esp_err_to_name(ret));
        return;
    }
    ESP_LOGI(TAG, "✓ BT controller enabled");

    ret = esp_bluedroid_init();
    if (ret) {
        ESP_LOGE(TAG, "✗ Bluedroid init failed: %s", esp_err_to_name(ret));
        return;
    }
    ESP_LOGI(TAG, "✓ Bluedroid initialized");

    ret = esp_bluedroid_enable();
    if (ret) {
        ESP_LOGE(TAG, "✗ Bluedroid enable failed: %s", esp_err_to_name(ret));
        return;
    }
    ESP_LOGI(TAG, "✓ Bluedroid enabled");

    esp_ble_gap_register_callback(gap_event_handler);
    esp_ble_gatts_register_callback(gatts_event_handler);
    ESP_LOGI(TAG, "✓ Callbacks registered");

    esp_ble_gatts_app_register(0);
    ESP_LOGI(TAG, "✓ GATT app registered");

    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "Waiting for '%s' to appear...", DEVICE_NAME);
    ESP_LOGI(TAG, "========================================");

    uint32_t msg_count = 0;
    uint32_t log_interval = 0;
    
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        log_interval++;
        
        if (conn_id == 0xFFFF && log_interval % 10 == 0) {
            ESP_LOGI(TAG, "Still advertising... Scan for '%s' on your phone", DEVICE_NAME);
        }
        
        if (conn_id != 0xFFFF && notify_enabled && gatts_if_global != ESP_GATT_IF_NONE) {
            snprintf((char*)char_value, sizeof(char_value), 
                    "Msg#%lu Time:%lu", 
                    (unsigned long)msg_count++,
                    (unsigned long)(esp_log_timestamp()/1000));
            
            uint16_t len = strlen((char*)char_value);
            
            esp_err_t send_ret = esp_ble_gatts_send_indicate(
                gatts_if_global, conn_id, char_handle,
                len, (uint8_t*)char_value, false
            );
            
            if (send_ret == ESP_OK) {
                ESP_LOGI(TAG, "→ Sent: %s", char_value);
            } else {
                ESP_LOGE(TAG, "✗ Send failed: %s", esp_err_to_name(send_ret));
            }
            
            vTaskDelay(pdMS_TO_TICKS(4000)); 
        } else if (conn_id != 0xFFFF && !notify_enabled && log_interval % 5 == 0) {
            ESP_LOGW(TAG, "⚠ Connected but notifications NOT enabled. Enable them in your app!");
        }
    }
}
