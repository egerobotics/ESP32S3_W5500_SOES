#ifndef __ESC_HW_H__
#define __ESC_HW_H__

#include <stdint.h>
#include "esp_eth.h"
#include "esc.h"

/* ESC register space size (16KB) */
#define ESC_REG_SIZE  0x4000

/* EtherCAT frame constants */
#define ETH_P_ECAT    0x88A4

/* Software ESC emulation context */
typedef struct {
    uint8_t regs[ESC_REG_SIZE];       /* ESC register space */
    esp_eth_handle_t eth_handle;       /* W5500 Ethernet handle */
    uint8_t mac_addr[6];               /* Local MAC address */
} esc_hw_t;

extern esc_hw_t esc_hw;

/* HAL functions required by SOES */
void ESC_read(uint16_t address, void *buf, uint16_t len);
void ESC_write(uint16_t address, void *buf, uint16_t len);
void ESC_init(const esc_cfg_t *cfg);
void ESC_reset(void);
void ESC_interrupt_enable(uint32_t mask);
void ESC_interrupt_disable(uint32_t mask);

/* Raw frame processing */
void esc_hw_process_frame(const uint8_t *frame, uint32_t len);
void esc_hw_setup_raw_mode(esp_eth_handle_t eth_handle);

#endif /* __ESC_HW_H__ */
