/*
 * ESP32-S3 + W5500 EtherCAT Slave (SOES)
 *
 * W5500 SPI Pins:
 *   MOSI: GPIO11, MISO: GPIO13, CLK: GPIO12
 *   CS: GPIO10, INT: GPIO14, RST: GPIO15
 */

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_eth.h"
#include "esp_eth_mac_spi.h"
#include "esp_event.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "driver/uart.h"

#include "ecat_slv.h"
#include "esc_hw.h"
#include "esc_eep.h"
#include "utypes.h"

static const char *TAG = "main";

/* W5500 SPI Pin Definitions */
#define W5500_SPI_HOST   SPI2_HOST
#define W5500_MOSI       GPIO_NUM_11
#define W5500_MISO       GPIO_NUM_13
#define W5500_SCLK       GPIO_NUM_12
#define W5500_CS         GPIO_NUM_10
#define W5500_INT        GPIO_NUM_14
#define W5500_RST        GPIO_NUM_15

#define W5500_SPI_CLOCK_MHZ  33

/* Digital I/O Pin Definitions */
#define DIN1_PIN   GPIO_NUM_1
#define DIN2_PIN   GPIO_NUM_2
#define DIN3_PIN   GPIO_NUM_4
#define DOUT1_PIN  GPIO_NUM_5
#define DOUT2_PIN  GPIO_NUM_6
#define DOUT3_PIN  GPIO_NUM_7

/* UART1 Pin Definitions */
#define UART_PORT_NUM  UART_NUM_1
#define UART_TX_PIN    GPIO_NUM_17
#define UART_RX_PIN    GPIO_NUM_18
#define UART_BUF_SIZE  256

/* Virtual DIN states (set via UART) */
static volatile uint8_t vdin1 = 0;
static volatile uint8_t vdin2 = 0;
static volatile uint8_t vdin3 = 0;

/* Previous DOUT states for change detection */
static uint8_t prev_dout1 = 0xFF;
static uint8_t prev_dout2 = 0xFF;
static uint8_t prev_dout3 = 0xFF;

/* Ethernet handle - global for HAL access */
esp_eth_handle_t g_eth_handle = NULL;

/* Application process data */
_Objects Obj;

/* Event group for Ethernet link status */
static EventGroupHandle_t eth_event_group;
#define ETH_CONNECTED_BIT BIT0

/* ---- Ethernet Event Handlers ---- */

static void eth_event_handler(void *arg, esp_event_base_t event_base,
                              int32_t event_id, void *event_data)
{
    switch (event_id) {
    case ETHERNET_EVENT_CONNECTED:
        ESP_LOGI(TAG, "Ethernet Link Up");
        xEventGroupSetBits(eth_event_group, ETH_CONNECTED_BIT);
        break;
    case ETHERNET_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "Ethernet Link Down");
        xEventGroupClearBits(eth_event_group, ETH_CONNECTED_BIT);
        break;
    case ETHERNET_EVENT_START:
        ESP_LOGI(TAG, "Ethernet Started");
        break;
    case ETHERNET_EVENT_STOP:
        ESP_LOGI(TAG, "Ethernet Stopped");
        break;
    default:
        break;
    }
}

/* ---- W5500 Initialization ---- */

static esp_err_t w5500_init(void)
{
    esp_err_t ret;

    /* Install GPIO ISR service (needed for W5500 interrupt) */
    gpio_install_isr_service(0);

    /* Reset W5500 via GPIO */
    gpio_config_t rst_conf = {
        .pin_bit_mask = (1ULL << W5500_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&rst_conf);
    gpio_set_level(W5500_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(W5500_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));

    /* SPI Bus */
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = W5500_MOSI,
        .miso_io_num = W5500_MISO,
        .sclk_io_num = W5500_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };
    ret = spi_bus_initialize(W5500_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPI bus init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    /* SPI Device Config */
    spi_device_interface_config_t dev_cfg = {
        .mode = 0,
        .clock_speed_hz = W5500_SPI_CLOCK_MHZ * 1000 * 1000,
        .spics_io_num = W5500_CS,
        .queue_size = 20,
    };

    /* W5500 MAC */
    eth_w5500_config_t w5500_cfg = ETH_W5500_DEFAULT_CONFIG(W5500_SPI_HOST, &dev_cfg);
    w5500_cfg.int_gpio_num = W5500_INT;

    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    esp_eth_mac_t *mac = esp_eth_mac_new_w5500(&w5500_cfg, &mac_cfg);
    if (!mac) {
        ESP_LOGE(TAG, "W5500 MAC create failed");
        return ESP_FAIL;
    }

    /* W5500 PHY */
    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.reset_gpio_num = -1;  /* Already reset manually */
    esp_eth_phy_t *phy = esp_eth_phy_new_w5500(&phy_cfg);
    if (!phy) {
        ESP_LOGE(TAG, "W5500 PHY create failed");
        return ESP_FAIL;
    }

    /* Install Ethernet driver */
    esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(mac, phy);
    ret = esp_eth_driver_install(&eth_cfg, &g_eth_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Ethernet driver install failed: %s", esp_err_to_name(ret));
        return ret;
    }

    /* Set MAC address */
    uint8_t mac_addr[6] = {0x02, 0x00, 0x00, 0x12, 0x34, 0x56};
    esp_eth_ioctl(g_eth_handle, ETH_CMD_S_MAC_ADDR, mac_addr);

    /* Enable promiscuous mode to receive EtherCAT frames (EtherType 0x88A4) */
    bool promisc = true;
    esp_eth_ioctl(g_eth_handle, ETH_CMD_S_PROMISCUOUS, &promisc);

    /* Setup raw frame mode for EtherCAT */
    esc_hw_setup_raw_mode(g_eth_handle);

    /* Start Ethernet */
    ret = esp_eth_start(g_eth_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Ethernet start failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "W5500 Ethernet initialized (promiscuous mode)");
    return ESP_OK;
}

/* ---- Digital I/O Initialization ---- */

static void dio_init(void)
{
    /* Configure digital inputs with pull-up */
    gpio_config_t in_conf = {
        .pin_bit_mask = (1ULL << DIN1_PIN) | (1ULL << DIN2_PIN) | (1ULL << DIN3_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&in_conf);

    /* Configure digital outputs */
    gpio_config_t out_conf = {
        .pin_bit_mask = (1ULL << DOUT1_PIN) | (1ULL << DOUT2_PIN) | (1ULL << DOUT3_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&out_conf);

    gpio_set_level(DOUT1_PIN, 0);
    gpio_set_level(DOUT2_PIN, 0);
    gpio_set_level(DOUT3_PIN, 0);

    ESP_LOGI(TAG, "Digital I/O initialized: IN(1,2,4) OUT(5,6,7)");
}

/* ---- UART1 ---- */

static void uart_init(void)
{
    const uart_config_t uart_config = {
        .baud_rate = 115200,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_param_config(UART_PORT_NUM, &uart_config);
    uart_set_pin(UART_PORT_NUM, UART_TX_PIN, UART_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    uart_driver_install(UART_PORT_NUM, UART_BUF_SIZE, UART_BUF_SIZE, 0, NULL, 0);
    ESP_LOGI(TAG, "UART1 initialized: TX=GPIO17 RX=GPIO18 115200 8N1");
}

static void uart_send_dout_status(void)
{
    /* Send DOUT status only when changed */
    uint8_t d1 = Obj.RxPDO.dout1 ? 1 : 0;
    uint8_t d2 = Obj.RxPDO.dout2 ? 1 : 0;
    uint8_t d3 = Obj.RxPDO.dout3 ? 1 : 0;

    if (d1 != prev_dout1 || d2 != prev_dout2 || d3 != prev_dout3) {
        prev_dout1 = d1;
        prev_dout2 = d2;
        prev_dout3 = d3;
        char buf[32];
        int len = snprintf(buf, sizeof(buf), "DO:%d%d%d\r\n", d1, d2, d3);
        uart_write_bytes(UART_PORT_NUM, buf, len);
    }
}

static void uart_rx_task(void *arg)
{
    uint8_t data[UART_BUF_SIZE];
    while (1) {
        int len = uart_read_bytes(UART_PORT_NUM, data, sizeof(data) - 1, 50 / portTICK_PERIOD_MS);
        if (len > 0) {
            for (int i = 0; i < len; i++) {
                char reply[32];
                int rlen = 0;
                switch (data[i]) {
                case '1':
                    vdin1 = !vdin1;
                    rlen = snprintf(reply, sizeof(reply), "DIN1=%d\r\n", vdin1);
                    break;
                case '2':
                    vdin2 = !vdin2;
                    rlen = snprintf(reply, sizeof(reply), "DIN2=%d\r\n", vdin2);
                    break;
                case '3':
                    vdin3 = !vdin3;
                    rlen = snprintf(reply, sizeof(reply), "DIN3=%d\r\n", vdin3);
                    break;
                }
                if (rlen > 0) {
                    uart_write_bytes(UART_PORT_NUM, reply, rlen);
                }
            }
        }
    }
}

/* ---- SOES State Change Callbacks ---- */

static void cb_pre_state(uint8_t *as, uint8_t *an)
{
    ESP_LOGI(TAG, "State change: current=0x%02X requested=0x%02X", *as, *an);
    /* Log SM register contents for debugging */
    uint8_t sm0[8], sm1[8], sm2[8], sm3[8];
    ESC_read(0x0800, sm0, 8);
    ESC_read(0x0808, sm1, 8);
    ESC_read(0x0810, sm2, 8);
    ESC_read(0x0818, sm3, 8);
    ESP_LOGI(TAG, "SM0: addr=0x%04X len=%d ctrl=0x%02X act=0x%02X",
             sm0[0]|(sm0[1]<<8), sm0[2]|(sm0[3]<<8), sm0[4], sm0[6]);
    ESP_LOGI(TAG, "SM1: addr=0x%04X len=%d ctrl=0x%02X act=0x%02X",
             sm1[0]|(sm1[1]<<8), sm1[2]|(sm1[3]<<8), sm1[4], sm1[6]);
    ESP_LOGI(TAG, "SM2: addr=0x%04X len=%d ctrl=0x%02X act=0x%02X",
             sm2[0]|(sm2[1]<<8), sm2[2]|(sm2[3]<<8), sm2[4], sm2[6]);
    ESP_LOGI(TAG, "SM3: addr=0x%04X len=%d ctrl=0x%02X act=0x%02X",
             sm3[0]|(sm3[1]<<8), sm3[2]|(sm3[3]<<8), sm3[4], sm3[6]);
}

static void cb_post_state(uint8_t *as, uint8_t *an)
{
    ESP_LOGI(TAG, "State after: AL=0x%02X ALnew=0x%02X", *as, *an);
}

/* ---- SOES Application Callbacks ---- */

static uint32_t cb_input_cnt = 0;

void cb_get_inputs(void)
{
    /* DIN from UART (virtual) */
    Obj.TxPDO.din1 = vdin1;
    Obj.TxPDO.din2 = vdin2;
    Obj.TxPDO.din3 = vdin3;
    cb_input_cnt++;
}

void cb_set_outputs(void)
{
    /* DOUT to GPIO */
    gpio_set_level(DOUT1_PIN, Obj.RxPDO.dout1 ? 1 : 0);
    gpio_set_level(DOUT2_PIN, Obj.RxPDO.dout2 ? 1 : 0);
    gpio_set_level(DOUT3_PIN, Obj.RxPDO.dout3 ? 1 : 0);

    /* Report DOUT changes to UART */
    uart_send_dout_status();
}

/* ---- SOES Cyclic Task ---- */

static void soes_task(void *arg)
{
    ESP_LOGI(TAG, "SOES task started, waiting for link...");

    xEventGroupWaitBits(eth_event_group, ETH_CONNECTED_BIT, pdFALSE, pdTRUE, portMAX_DELAY);
    ESP_LOGI(TAG, "Link up, starting EtherCAT slave");

    /* Initialize EEPROM emulation */
    EEP_init();

    static esc_cfg_t esc_cfg = {
        .user_arg = NULL,
        .use_interrupt = 0,
        .watchdog_cnt = 1000,
        .skip_default_initialization = false,
        .set_defaults_hook = NULL,
        .pre_state_change_hook = cb_pre_state,
        .post_state_change_hook = cb_post_state,
        .application_hook = NULL,
        .safeoutput_override = NULL,
        .pre_object_download_hook = NULL,
        .post_object_download_hook = NULL,
        .pre_object_upload_hook = NULL,
        .post_object_upload_hook = NULL,
        .rxpdo_override = NULL,
        .txpdo_override = NULL,
        .esc_hw_interrupt_enable = NULL,
        .esc_hw_interrupt_disable = NULL,
        .esc_hw_eep_handler = EEP_process,
        .esc_check_dc_handler = NULL,
    };

    ecat_slv_init(&esc_cfg);
    ESP_LOGI(TAG, "EtherCAT slave initialized");

    uint32_t loop_cnt = 0;
    while (1) {
        /* Update ALevent before SOES poll - required for polling mode */
        CC_ATOMIC_SET(ESCvar.ALevent, ESC_ALeventread());

        ecat_slv();
        loop_cnt++;
        if ((loop_cnt % 500) == 0) {
            extern uint32_t esc_hw_get_frame_count(void);
            extern uint32_t esc_hw_get_tx_count(void);
            extern uint32_t esc_hw_get_tx_errors(void);
            extern uint32_t esc_hw_get_wkc_total(void);
            extern uint32_t esc_hw_get_eep_reads(void);
            extern uint32_t esc_hw_get_eep_last_addr(void);
            ESP_LOGI(TAG, "AL=0x%02X cb_in=%lu din=%d%d%d dout=%d%d%d",
                     ESCvar.ALstatus,
                     (unsigned long)cb_input_cnt,
                     Obj.TxPDO.din1, Obj.TxPDO.din2, Obj.TxPDO.din3,
                     Obj.RxPDO.dout1, Obj.RxPDO.dout2, Obj.RxPDO.dout3);
        }
        vTaskDelay(1);
    }
}

/* ---- Main ---- */

void app_main(void)
{
    ESP_LOGI(TAG, "ESP32-S3 EtherCAT Slave (SOES + W5500)");

    eth_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, &eth_event_handler, NULL));

    dio_init();
    uart_init();

    /* UART test message */
    const char *test_msg = "Hello World!\r\n";
    uart_write_bytes(UART_PORT_NUM, test_msg, strlen(test_msg));

    ESP_ERROR_CHECK(w5500_init());

    /* UART RX task */
    xTaskCreate(uart_rx_task, "uart_rx", 4096, NULL, 5, NULL);

    xTaskCreate(soes_task, "soes", 8192, NULL, 5, NULL);
}
