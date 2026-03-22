#ifndef __UTYPES_H__
#define __UTYPES_H__

#include <stdint.h>

/*
 * Digital I/O: 3 inputs + 3 outputs
 *
 * Inputs  (GPIO 1, 2, 4) -> TxPDO (Slave -> Master)
 * Outputs (GPIO 5, 6, 7) -> RxPDO (Master -> Slave)
 */

/* TxPDO: Inputs (Slave -> Master) */
typedef struct {
    uint8_t din1;    /* GPIO 1 */
    uint8_t din2;    /* GPIO 2 */
    uint8_t din3;    /* GPIO 4 */
} _TxPDO;

/* RxPDO: Outputs (Master -> Slave) */
typedef struct {
    uint8_t dout1;   /* GPIO 5 */
    uint8_t dout2;   /* GPIO 6 */
    uint8_t dout3;   /* GPIO 7 */
} _RxPDO;

/* Application object data */
typedef struct {
    _TxPDO TxPDO;
    _RxPDO RxPDO;
} _Objects;

extern _Objects Obj;

#endif /* __UTYPES_H__ */
