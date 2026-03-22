/*
 * W5500 Hardware Abstraction Layer for SOES
 *
 * Software ESC emulation: maintains ESC register space in RAM
 * and processes raw EtherCAT frames via W5500.
 */

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_eth.h"
#include "esc.h"
#include "esc_hw.h"
#include "esc_eep.h"

static const char *TAG = "esc_hw";

/* Global ESC hardware context */
esc_hw_t esc_hw;

/* Spinlock for ESC register access (fast, ISR-safe) */
static portMUX_TYPE esc_spinlock = portMUX_INITIALIZER_UNLOCKED;

/* Debug counters */
static uint32_t ecat_frame_cnt = 0;
static uint32_t ecat_tx_cnt = 0;
static uint32_t ecat_tx_err = 0;
static uint32_t ecat_wkc_total = 0;

/* ---- ESC Register Read/Write ---- */

void ESC_read(uint16_t address, void *buf, uint16_t len)
{
    if ((address + len) <= ESC_REG_SIZE) {
        taskENTER_CRITICAL(&esc_spinlock);
        memcpy(buf, &esc_hw.regs[address], len);
        taskEXIT_CRITICAL(&esc_spinlock);
    }
}

void ESC_write(uint16_t address, void *buf, uint16_t len)
{
    if ((address + len) <= ESC_REG_SIZE) {
        taskENTER_CRITICAL(&esc_spinlock);
        memcpy(&esc_hw.regs[address], buf, len);
        taskEXIT_CRITICAL(&esc_spinlock);
    }
}

void ESC_interrupt_enable(uint32_t mask)
{
    /* Software ESC: no-op */
}

void ESC_interrupt_disable(uint32_t mask)
{
    /* Software ESC: no-op */
}

/* ---- Inline EEPROM Handler ---- */

/*
 * Handle EEPROM commands immediately when master writes to
 * EEPROM control register. This must happen within the same
 * frame processing so the master sees results in the next read.
 */
static uint32_t eep_read_cnt = 0;
static uint32_t eep_last_addr = 0xFFFFFFFF;

static void esc_eep_handle_inline(void)
{
    uint16_t eecontstat;
    memcpy(&eecontstat, &esc_hw.regs[ESCREG_EECONTSTAT], 2);

    uint8_t cmd = (eecontstat >> 8) & 0x07;  /* cmdReg bits [10:8] */
    if (cmd == 0) return;  /* No command */

    uint32_t addr;
    memcpy(&addr, &esc_hw.regs[ESCREG_EECONTSTAT + 2], 4);  /* EEPROM address (words) */

    if (cmd == EEP_CMD_READ) {
        uint8_t eep_buf[8] = {0};
        EEP_read(addr * 2, eep_buf, 8);
        memcpy(&esc_hw.regs[ESCREG_EEDATA], eep_buf, 8);
        eep_read_cnt++;
        eep_last_addr = addr;
    } else if (cmd == EEP_CMD_WRITE) {
        uint8_t eep_buf[2];
        memcpy(eep_buf, &esc_hw.regs[ESCREG_EEDATA], 2);
        EEP_write(addr * 2, eep_buf, 2);
    } else if (cmd == EEP_CMD_RELOAD) {
        /* Reload: read config area word at requested address */
        uint8_t eep_buf[8] = {0};
        EEP_read(addr * 2, eep_buf, 8);
        memcpy(&esc_hw.regs[ESCREG_EEDATA], eep_buf, 8);
        eep_read_cnt++;
    }

    /* Clear command and busy flag */
    eecontstat &= ~(0x0700);  /* Clear cmdReg */
    eecontstat &= ~(0x8000);  /* Clear busy */
    memcpy(&esc_hw.regs[ESCREG_EECONTSTAT], &eecontstat, 2);
}

uint32_t esc_hw_get_eep_reads(void) { return eep_read_cnt; }
uint32_t esc_hw_get_eep_last_addr(void) { return eep_last_addr; }

/* Check if a register write touches the EEPROM control register */
static inline int is_eeprom_write(uint16_t reg_addr, uint16_t data_len)
{
    return (reg_addr <= ESCREG_EECONTSTAT && (reg_addr + data_len) > ESCREG_EECONTSTAT);
}

/* ---- EtherCAT Frame Processing ---- */

#define ECAT_CMD_NOP   0x00
#define ECAT_CMD_APRD  0x01
#define ECAT_CMD_APWR  0x02
#define ECAT_CMD_APRW  0x03
#define ECAT_CMD_FPRD  0x04
#define ECAT_CMD_FPWR  0x05
#define ECAT_CMD_FPRW  0x06
#define ECAT_CMD_BRD   0x07
#define ECAT_CMD_BWR   0x08
#define ECAT_CMD_BRW   0x09
#define ECAT_CMD_LRD   0x0A
#define ECAT_CMD_LWR   0x0B
#define ECAT_CMD_LRW   0x0C

/* EtherCAT datagram header (10 bytes) */
typedef struct __attribute__((packed)) {
    uint8_t  cmd;
    uint8_t  idx;
    union {
        struct {
            uint16_t adp;
            uint16_t ado;
        };
        uint32_t laddr;
    };
    uint16_t len_flags;
    uint16_t irq;
} ecat_datagram_hdr_t;

static uint16_t get_station_address(void)
{
    uint16_t addr;
    memcpy(&addr, &esc_hw.regs[0x0010], 2);
    return addr;
}

static int check_auto_inc(uint16_t adp)
{
    return (adp == 0x0000);
}

static int check_configured_addr(uint16_t adp)
{
    return (adp == get_station_address());
}

/*
 * FMMU types:
 * 0x01 = Read (slave -> master, inputs)
 * 0x02 = Write (master -> slave, outputs)
 * 0x03 = Read+Write
 */
#define FMMU_TYPE_READ  0x01
#define FMMU_TYPE_WRITE 0x02

static int fmmu_logical_to_physical(uint32_t laddr, uint16_t *phys_addr, uint16_t *len)
{
    for (int i = 0; i < 8; i++) {
        uint16_t fmmu_base = 0x0600 + (i * 16);
        uint32_t log_start;
        uint16_t log_len;
        uint16_t phys_start;

        memcpy(&log_start, &esc_hw.regs[fmmu_base + 0], 4);
        memcpy(&log_len, &esc_hw.regs[fmmu_base + 4], 2);
        memcpy(&phys_start, &esc_hw.regs[fmmu_base + 8], 2);

        uint8_t fmmu_active = esc_hw.regs[fmmu_base + 12];
        if (!(fmmu_active & 0x01)) continue;

        if (laddr >= log_start && laddr < (log_start + log_len)) {
            *phys_addr = phys_start + (uint16_t)(laddr - log_start);
            *len = log_len - (uint16_t)(laddr - log_start);
            return 1;
        }
    }
    return 0;
}

/*
 * Process LRW across multiple FMMUs.
 * For each FMMU that overlaps the logical address range:
 *   - FMMU type WRITE: copy frame data → ESC registers (outputs)
 *   - FMMU type READ:  copy ESC registers → frame data (inputs)
 */
static uint16_t process_lrw(uint32_t laddr, uint8_t *data, uint16_t data_len)
{
    uint16_t wkc_rd = 0, wkc_wr = 0;

    for (int i = 0; i < 8; i++) {
        uint16_t fmmu_base = 0x0600 + (i * 16);
        uint32_t log_start;
        uint16_t log_len;
        uint16_t phys_start;
        uint8_t fmmu_type;

        uint8_t fmmu_active = esc_hw.regs[fmmu_base + 12];
        if (!(fmmu_active & 0x01)) continue;

        memcpy(&log_start, &esc_hw.regs[fmmu_base + 0], 4);
        memcpy(&log_len, &esc_hw.regs[fmmu_base + 4], 2);
        memcpy(&phys_start, &esc_hw.regs[fmmu_base + 8], 2);
        fmmu_type = esc_hw.regs[fmmu_base + 11];  /* FMMU type byte */

        /* Calculate overlap between datagram and this FMMU */
        uint32_t log_end = log_start + log_len;
        uint32_t dat_end = laddr + data_len;

        uint32_t overlap_start = (laddr > log_start) ? laddr : log_start;
        uint32_t overlap_end = (dat_end < log_end) ? dat_end : log_end;

        if (overlap_start >= overlap_end) continue;  /* No overlap */

        uint16_t copy_len = (uint16_t)(overlap_end - overlap_start);
        uint16_t data_offset = (uint16_t)(overlap_start - laddr);
        uint16_t phys_offset = phys_start + (uint16_t)(overlap_start - log_start);

        if ((phys_offset + copy_len) > ESC_REG_SIZE) continue;

        if (fmmu_type & FMMU_TYPE_READ) {
            /* Read: ESC registers → frame (inputs) */
            memcpy(&data[data_offset], &esc_hw.regs[phys_offset], copy_len);
            wkc_rd = 1;
            /* Set SM3 event (inputs read) */
            esc_hw.regs[ESCREG_ALEVENT] |= (ESCREG_ALEVENT_SM3 & 0xFF);
            esc_hw.regs[ESCREG_ALEVENT + 1] |= (ESCREG_ALEVENT_SM3 >> 8);
        }
        if (fmmu_type & FMMU_TYPE_WRITE) {
            /* Write: frame → ESC registers (outputs) */
            memcpy(&esc_hw.regs[phys_offset], &data[data_offset], copy_len);
            wkc_wr = 1;
            /* Set SM2 event (outputs written) */
            esc_hw.regs[ESCREG_ALEVENT] |= (ESCREG_ALEVENT_SM2 & 0xFF);
            esc_hw.regs[ESCREG_ALEVENT + 1] |= (ESCREG_ALEVENT_SM2 >> 8);
        }
    }

    /* WKC: read=1, write=1, read+write=3 */
    return wkc_rd + (wkc_wr * 2);
}

static uint16_t process_datagram(ecat_datagram_hdr_t *hdr, uint8_t *data)
{
    uint16_t data_len = hdr->len_flags & 0x07FF;
    uint16_t wkc = 0;
    uint16_t reg_addr;

    switch (hdr->cmd) {
    case ECAT_CMD_APRD:
        if (check_auto_inc(hdr->adp)) {
            reg_addr = hdr->ado;
            if ((reg_addr + data_len) <= ESC_REG_SIZE) {
                memcpy(data, &esc_hw.regs[reg_addr], data_len);
                wkc = 1;
            }
            hdr->adp++;
        }
        break;

    case ECAT_CMD_APWR:
        if (check_auto_inc(hdr->adp)) {
            reg_addr = hdr->ado;
            if ((reg_addr + data_len) <= ESC_REG_SIZE) {
                memcpy(&esc_hw.regs[reg_addr], data, data_len);
                wkc = 1;
            }
            hdr->adp++;
        }
        break;

    case ECAT_CMD_APRW:
        if (check_auto_inc(hdr->adp)) {
            reg_addr = hdr->ado;
            if ((reg_addr + data_len) <= ESC_REG_SIZE) {
                uint8_t tmp[512];
                uint16_t copy_len = data_len < sizeof(tmp) ? data_len : sizeof(tmp);
                memcpy(tmp, &esc_hw.regs[reg_addr], copy_len);
                memcpy(&esc_hw.regs[reg_addr], data, copy_len);
                memcpy(data, tmp, copy_len);
                wkc = 3;
            }
            hdr->adp++;
        }
        break;

    case ECAT_CMD_FPRD:
        if (check_configured_addr(hdr->adp)) {
            reg_addr = hdr->ado;
            if ((reg_addr + data_len) <= ESC_REG_SIZE) {
                memcpy(data, &esc_hw.regs[reg_addr], data_len);
                wkc = 1;
            }
        }
        break;

    case ECAT_CMD_FPWR:
        if (check_configured_addr(hdr->adp)) {
            reg_addr = hdr->ado;
            if ((reg_addr + data_len) <= ESC_REG_SIZE) {
                memcpy(&esc_hw.regs[reg_addr], data, data_len);
                wkc = 1;
            }
        }
        break;

    case ECAT_CMD_FPRW:
        if (check_configured_addr(hdr->adp)) {
            reg_addr = hdr->ado;
            if ((reg_addr + data_len) <= ESC_REG_SIZE) {
                uint8_t tmp[512];
                uint16_t copy_len = data_len < sizeof(tmp) ? data_len : sizeof(tmp);
                memcpy(tmp, &esc_hw.regs[reg_addr], copy_len);
                memcpy(&esc_hw.regs[reg_addr], data, copy_len);
                memcpy(data, tmp, copy_len);
                wkc = 3;
            }
        }
        break;

    case ECAT_CMD_BRD:
        reg_addr = hdr->ado;
        if ((reg_addr + data_len) <= ESC_REG_SIZE) {
            for (uint16_t i = 0; i < data_len; i++) {
                data[i] |= esc_hw.regs[reg_addr + i];
            }
            wkc = 1;
        }
        break;

    case ECAT_CMD_BWR:
        reg_addr = hdr->ado;
        if ((reg_addr + data_len) <= ESC_REG_SIZE) {
            memcpy(&esc_hw.regs[reg_addr], data, data_len);
            wkc = 1;
        }
        break;

    case ECAT_CMD_BRW:
        reg_addr = hdr->ado;
        if ((reg_addr + data_len) <= ESC_REG_SIZE) {
            uint8_t tmp[512];
            uint16_t copy_len = data_len < sizeof(tmp) ? data_len : sizeof(tmp);
            memcpy(tmp, &esc_hw.regs[reg_addr], copy_len);
            memcpy(&esc_hw.regs[reg_addr], data, copy_len);
            memcpy(data, tmp, copy_len);
            wkc = 3;
        }
        break;

    case ECAT_CMD_LRD:
    case ECAT_CMD_LWR:
    case ECAT_CMD_LRW: {
        wkc = process_lrw(hdr->laddr, data, data_len);
        break;
    }

    default:
        break;
    }

    return wkc;
}

void esc_hw_process_frame(const uint8_t *frame, uint32_t len)
{
    if (len < 16) return;

    uint16_t ethertype = (frame[12] << 8) | frame[13];
    if (ethertype != ETH_P_ECAT) return;

    uint16_t ecat_hdr = frame[14] | (frame[15] << 8);
    uint16_t ecat_len = ecat_hdr & 0x07FF;

    uint8_t resp[1600];
    if (len > sizeof(resp)) return;
    memcpy(resp, frame, len);

    /* Do NOT modify Ethernet header - EtherCAT frames pass through
     * slaves with the same header, only payload/WKC changes */

    taskENTER_CRITICAL(&esc_spinlock);

    uint32_t offset = 16;
    while (offset < (16u + ecat_len) && (offset + sizeof(ecat_datagram_hdr_t)) <= len) {
        ecat_datagram_hdr_t *hdr = (ecat_datagram_hdr_t *)&resp[offset];
        uint16_t data_len = hdr->len_flags & 0x07FF;
        uint8_t more = (hdr->len_flags >> 15) & 0x01;

        uint32_t data_offset = offset + sizeof(ecat_datagram_hdr_t);
        if ((data_offset + data_len + 2) > len) break;

        uint8_t *data = &resp[data_offset];
        uint16_t wkc = process_datagram(hdr, data);

        /* Check EEPROM after each write datagram */
        esc_eep_handle_inline();

        uint16_t *wkc_ptr = (uint16_t *)&resp[data_offset + data_len];
        *wkc_ptr += wkc;
        ecat_wkc_total += wkc;

        offset = data_offset + data_len + 2;
        if (!more) break;
    }

    /* Set AL Event flags */
    esc_hw.regs[ESCREG_ALEVENT] |= ESCREG_ALEVENT_CONTROL;

    taskEXIT_CRITICAL(&esc_spinlock);

    if (esc_hw.eth_handle) {
        esp_err_t tx_ret = esp_eth_transmit(esc_hw.eth_handle, resp, len);
        if (tx_ret == ESP_OK) {
            ecat_tx_cnt++;
        } else {
            ecat_tx_err++;
        }
    }
}

/* ---- Raw Frame Receive Hook ---- */

static esp_err_t eth_raw_recv_hook(esp_eth_handle_t eth_handle, uint8_t *buffer,
                                    uint32_t length, void *priv)
{
    if (length >= 14) {
        uint16_t ethertype = (buffer[12] << 8) | buffer[13];
        if (ethertype == ETH_P_ECAT) {
            ecat_frame_cnt++;
            esc_hw_process_frame(buffer, length);
            free(buffer);
            return ESP_OK;
        }
    }
    free(buffer);
    return ESP_OK;
}

uint32_t esc_hw_get_frame_count(void) { return ecat_frame_cnt; }
uint32_t esc_hw_get_tx_count(void) { return ecat_tx_cnt; }
uint32_t esc_hw_get_tx_errors(void) { return ecat_tx_err; }
uint32_t esc_hw_get_wkc_total(void) { return ecat_wkc_total; }

void esc_hw_setup_raw_mode(esp_eth_handle_t eth_handle)
{
    esc_hw.eth_handle = eth_handle;
    esp_eth_ioctl(eth_handle, ETH_CMD_G_MAC_ADDR, esc_hw.mac_addr);
    esp_eth_update_input_path(eth_handle, eth_raw_recv_hook, NULL);
    ESP_LOGI(TAG, "Raw EtherCAT frame processing enabled");
}

/* ---- Initialization ---- */

void ESC_init(const esc_cfg_t *cfg)
{
    memset(esc_hw.regs, 0, ESC_REG_SIZE);

    /* ESC identity registers */
    esc_hw.regs[0x0000] = 0x04;  /* Type */
    esc_hw.regs[0x0001] = 0x11;  /* Revision */
    esc_hw.regs[0x0005] = 4;     /* Number of SyncManagers */

    uint16_t ramsize = ESC_REG_SIZE;
    memcpy(&esc_hw.regs[0x0006], &ramsize, 2);

    /* DL Status: link up on port 0, communication established */
    uint16_t dl_status = 0x0135;  /* Signal detection, Loop port0, Comm established */
    memcpy(&esc_hw.regs[0x0110], &dl_status, 2);

    /* AL Status: INIT state */
    uint8_t al_status = ESCinit;
    memcpy(&esc_hw.regs[ESCREG_ALSTATUS], &al_status, 1);

    /* EEPROM Control/Status: emulated EEPROM, not busy */
    uint16_t eep_status = 0x0060;  /* eeEmulated=1, eightByteRead=1 */
    memcpy(&esc_hw.regs[ESCREG_EECONTSTAT], &eep_status, 2);

    /* ESC supported features */
    uint8_t fmmu_count = 4;
    esc_hw.regs[0x0004] = fmmu_count;  /* Number of supported FMMUs */

    ESP_LOGI(TAG, "Software ESC initialized (W5500)");
}

void ESC_reset(void)
{
    ESC_init(NULL);
}
