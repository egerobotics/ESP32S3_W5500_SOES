#ifndef __ECAT_OPTIONS_H__
#define __ECAT_OPTIONS_H__

#include "utypes.h"

/* SOES Configuration */

#define USE_FOE          0
#define USE_EOE          0
#define USE_COE          1

/* Mailbox sizes */
#define MBXSIZE          128
#define MBXSIZEBOOT      128
#define MBXBUFFERS       3

/* SyncManager configuration - names must match SOES options.h */
#define MBX0_sma         0x1000   /* SM0: Mailbox Out start address */
#define MBX0_sml         MBXSIZE
#define MBX0_smc         0x26
#define MBX1_sma         0x1080   /* SM1: Mailbox In start address */
#define MBX1_sml         MBXSIZE
#define MBX1_smc         0x22

#define SM2_sma          0x1100   /* SM2: Process Data Out start address */
#define SM2_smc          0x24
#define SM2_act          1
#define SM3_sma          0x1180   /* SM3: Process Data In start address */
#define SM3_smc          0x20
#define SM3_act          1

/* Max PDO mappings */
#define MAX_MAPPINGS_SM2 3
#define MAX_MAPPINGS_SM3 3

/* Max processdata sizes */
#define MAX_RXPDO_SIZE   sizeof(_RxPDO)
#define MAX_TXPDO_SIZE   sizeof(_TxPDO)

/* EtherCAT slave identity */
#define VENDOR_ID        0x00000001
#define PRODUCT_CODE     0x00005332
#define REVISION_NUMBER  0x00000002

#endif /* __ECAT_OPTIONS_H__ */
