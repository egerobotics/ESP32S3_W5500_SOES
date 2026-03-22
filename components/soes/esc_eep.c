/*
 * EEPROM Emulation for SOES on ESP32
 * Stores SII (Slave Information Interface) data in RAM.
 *
 * SII word format is little-endian uint16.
 * Multi-byte fields within a word: low byte first.
 * E.g., word with (byte0, byte1) = byte0 | (byte1 << 8)
 */

#include <string.h>
#include "esc_eep.h"
#include "esc.h"
#include "options.h"

/*
 * SII EEPROM content
 * Reference: ETG.2010 EtherCAT Slave Information (ESI)
 */
static uint16_t eep_data[] = {
    /* ===== Word 0-7: Configuration Area ===== */
    0x0000,     /* 0: PDI Control */
    0x0000,     /* 1: PDI Configuration */
    0x0000,     /* 2: Sync Impulse Length */
    0x0000,     /* 3: PDI Configuration2 */
    0x0000,     /* 4: Configured Station Alias */
    0x0000,     /* 5: Reserved */
    0x0000,     /* 6: Reserved */
    0x0000,     /* 7: Checksum (computed at init) */

    /* ===== Word 8-15: Identity ===== */
    0x0001, 0x0000,     /* 8-9:   Vendor ID = 0x00000001 */
    0x5332, 0x0000,     /* 10-11: Product Code = 0x00005332 */
    0x0002, 0x0000,     /* 12-13: Revision Number = 0x00000002 */
    0x0001, 0x0000,     /* 14-15: Serial Number = 0x00000001 */

    /* ===== Word 16-23: Reserved ===== */
    0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000,

    /* ===== Word 24-29: Bootstrap Mailbox ===== */
    0x1000,     /* 24: Receive Mailbox Offset */
    0x0080,     /* 25: Receive Mailbox Size (128) */
    0x1080,     /* 26: Send Mailbox Offset */
    0x0080,     /* 27: Send Mailbox Size (128) */
    0x0000, 0x0000,

    /* ===== Word 30-35: Standard Mailbox ===== */
    0x1000,     /* 30: Receive Mailbox Offset */
    0x0080,     /* 31: Receive Mailbox Size (128) */
    0x1080,     /* 32: Send Mailbox Offset */
    0x0080,     /* 33: Send Mailbox Size (128) */
    0x0000, 0x0000,

    /* ===== Word 36-39: Protocols ===== */
    0x0004,     /* 36: Mailbox Protocol (bit2=CoE) */
    0x0000,     /* 37: Reserved */
    0x0000,     /* 38: Reserved */
    0x0000,     /* 39: Reserved */

    /* ===== Word 40-41: Size/Version ===== */
    0x0400,     /* 40: EEPROM Size (1024 bytes) */
    0x0002,     /* 41: Version */

    /* ============================================
     * Categories
     * Each: [type:16][size:16][data:size*16bit]
     * ============================================ */

    /* ----- Category: General (type=30) ----- */
    0x001E,     /* Category Type = General */
    0x0010,     /* Category Size = 16 words */
    /* General data: 16 words */
    0x0001,     /* GroupIdx (string 1) */
    0x0000,     /* ImageIdx */
    0x0002,     /* OrderIdx (string 2) */
    0x0003,     /* NameIdx (string 3) */
    0x0000,     /* Reserved */
    0x0000,     /* CoE Details */
    0x0000,     /* FoE/EoE */
    0x0000,     /* SoE/DS402 */
    0x0000,     /* SysmanClass */
    0x0000,     /* Flags */
    0x0000,     /* CurrentOnEBus */
    0x0000,     /* GroupIdx2 */
    0x0000,     /* Pad */
    0x0011,     /* Physical Port (0x11 = MII on port 0) */
    0x0000,     /* Physical Memory Address */
    0x0000,     /* Reserved */

    /* ----- Category: FMMU (type=40) ----- */
    0x0028,     /* Category Type = FMMU */
    0x0002,     /* Category Size = 2 words (4 bytes = 4 FMMUs) */
    /* FMMU0=Outputs(1), FMMU1=Inputs(2), FMMU2=MbxOut(3), FMMU3=MbxIn(3) */
    0x0201,     /* FMMU0=0x01(Outputs), FMMU1=0x02(Inputs) */
    0x0303,     /* FMMU2=0x03(MbxState), FMMU3=0x03(MbxState) */

    /*
     * ----- Category: SM (type=41) -----
     * Each SM: 8 bytes = 4 words
     *   Word 0: Start Address
     *   Word 1: Length
     *   Word 2: (Status << 8) | Control
     *   Word 3: (Type << 8) | Enable
     * Type: 0=unused, 1=MbxOut, 2=MbxIn, 3=PdOut, 4=PdIn
     */
    0x0029,     /* Category Type = SM */
    0x0010,     /* Category Size = 16 words (4 SMs * 4 words) */
    /* SM0: Mailbox Out (Master -> Slave) */
    0x1000,     /* Start Address */
    0x0080,     /* Length = 128 */
    0x0026,     /* (status=0x00 << 8) | ctrl=0x26 */
    0x0101,     /* (type=0x01=MbxOut << 8) | enable=0x01 */
    /* SM1: Mailbox In (Slave -> Master) */
    0x1080,     /* Start Address */
    0x0080,     /* Length = 128 */
    0x0022,     /* (status=0x00 << 8) | ctrl=0x22 */
    0x0201,     /* (type=0x02=MbxIn << 8) | enable=0x01 */
    /* SM2: Process Data Out / Outputs (Master -> Slave) */
    0x1100,     /* Start Address */
    0x0003,     /* Length = 3 bytes (dout1+dout2+dout3) */
    0x0024,     /* (status=0x00 << 8) | ctrl=0x24 */
    0x0301,     /* (type=0x03=PdOut << 8) | enable=0x01 */
    /* SM3: Process Data In / Inputs (Slave -> Master) */
    0x1180,     /* Start Address */
    0x0003,     /* Length = 3 bytes (din1+din2+din3) */
    0x0020,     /* (status=0x00 << 8) | ctrl=0x20 */
    0x0401,     /* (type=0x04=PdIn << 8) | enable=0x01 */

    /*
     * ----- Category: TxPDO (type=50) - Inputs -----
     * Header: 4 words
     *   Word 0: PDO Index
     *   Word 1: (SM << 8) | nEntries
     *   Word 2: (NameIdx << 8) | DC_Sync
     *   Word 3: Flags
     * Each entry: 4 words
     *   Word 0: Index
     *   Word 1: (NameIdx << 8) | Subindex
     *   Word 2: (BitLen << 8) | DataType
     *   Word 3: Flags
     */
    0x0032,     /* Category Type = TxPDO */
    0x0010,     /* Category Size = 16 words (4 header + 3*4 entries) */
    /* Header */
    0x1A00,     /* PDO Index */
    0x0303,     /* (SM=3 << 8) | nEntries=3 */
    0x0400,     /* (NameIdx=4 << 8) | DC=0 */
    0x0000,     /* Flags */
    /* Entry 1: DIN1 */
    0x6000,     /* Index */
    0x0501,     /* (NameIdx=5 << 8) | Subindex=1 */
    0x0805,     /* (BitLen=8 << 8) | DataType=5=UNSIGNED8 */
    0x0000,     /* Flags */
    /* Entry 2: DIN2 */
    0x6000,     /* Index */
    0x0602,     /* (NameIdx=6 << 8) | Subindex=2 */
    0x0805,     /* (BitLen=8 << 8) | DataType=5=UNSIGNED8 */
    0x0000,     /* Flags */
    /* Entry 3: DIN3 */
    0x6000,     /* Index */
    0x0703,     /* (NameIdx=7 << 8) | Subindex=3 */
    0x0805,     /* (BitLen=8 << 8) | DataType=5=UNSIGNED8 */
    0x0000,     /* Flags */

    /* ----- Category: RxPDO (type=51) - Outputs ----- */
    0x0033,     /* Category Type = RxPDO */
    0x0010,     /* Category Size = 16 words (4 header + 3*4 entries) */
    /* Header */
    0x1600,     /* PDO Index */
    0x0203,     /* (SM=2 << 8) | nEntries=3 */
    0x0800,     /* (NameIdx=8 << 8) | DC=0 */
    0x0000,     /* Flags */
    /* Entry 1: DOUT1 */
    0x7000,     /* Index */
    0x0901,     /* (NameIdx=9 << 8) | Subindex=1 */
    0x0805,     /* (BitLen=8 << 8) | DataType=5=UNSIGNED8 */
    0x0000,     /* Flags */
    /* Entry 2: DOUT2 */
    0x7000,     /* Index */
    0x0A02,     /* (NameIdx=10 << 8) | Subindex=2 */
    0x0805,     /* (BitLen=8 << 8) | DataType=5=UNSIGNED8 */
    0x0000,     /* Flags */
    /* Entry 3: DOUT3 */
    0x7000,     /* Index */
    0x0B03,     /* (NameIdx=11 << 8) | Subindex=3 */
    0x0805,     /* (BitLen=8 << 8) | DataType=5=UNSIGNED8 */
    0x0000,     /* Flags */

    /*
     * ----- Category: Strings (type=10) -----
     * Format: [nStrings:1byte] then for each: [len:1byte][chars...]
     * Packed into uint16 words, little-endian
     */
    0x000A,     /* Category Type = Strings */
    0x0037,     /* Category Size = 55 words */

    /* Byte stream packed into words:
     * nStrings=11
     * Str1: "I/O"          (Group)
     * Str2: "ESP32S3"       (Order)
     * Str3: "ESP32S3_SOES"  (Name)
     * Str4: "Inputs"        (TxPDO name)
     * Str5: "DIN1"
     * Str6: "DIN2"
     * Str7: "DIN3"
     * Str8: "Outputs"       (RxPDO name)
     * Str9: "DOUT1"
     * Str10: "DOUT2"
     * Str11: "DOUT3"
     */

    /* nStrings=11, Str1: len=3, 'I' */
    0x030B,
    /* '/', 'O', Str2: len=7, 'E' */
    0x2F49, 0x074F, 0x5345,
    /* 'P', '3', '2', 'S' */
    0x3350, 0x5332,
    /* '3', Str3: len=12, 'E', 'S' */
    0x0C33, 0x5345,
    /* 'P', '3', '2', 'S' */
    0x3350, 0x5332,
    /* '3', '_', 'S', 'O' */
    0x5F33, 0x4F53,
    /* 'E', 'S', Str4: len=6, 'I' */
    0x5345, 0x4906,
    /* 'n', 'p', 'u', 't' */
    0x706E, 0x7475,
    /* 's', Str5: len=4, 'D', 'I' */
    0x0473, 0x4944,
    /* 'N', '1', Str6: len=4, 'D' */
    0x314E, 0x4404,
    /* 'I', 'N', '2', Str7: len=4 */
    0x4E49, 0x0432,
    /* 'D', 'I', 'N', '3' */
    0x4944, 0x334E,
    /* Str8: len=7, 'O', 'u', 't' */
    0x4F07, 0x7475,
    /* 'p', 'u', 't', 's' */
    0x7570, 0x7374,
    /* Str9: len=5, 'D', 'O', 'U' */
    0x4405, 0x554F,
    /* 'T', '1', Str10: len=5, 'D' */
    0x3154, 0x4405,
    /* 'O', 'U', 'T', '2' */
    0x554F, 0x3254,
    /* Str11: len=5, 'D', 'O', 'U' */
    0x4405, 0x554F,
    /* 'T', '3', pad */
    0x3354, 0x0000,

    /* ===== End marker ===== */
    0xFFFF,     /* Category Type = end */
    0x0000,     /* Size = 0 */
};

#define EEP_DATA_SIZE  sizeof(eep_data)

static void eep_compute_checksum(void)
{
    /* CRC-8 over first 7 words (14 bytes), result in word 7 */
    uint8_t *p = (uint8_t *)eep_data;
    uint8_t crc = 0xFF;
    for (int i = 0; i < 14; i++) {
        crc ^= p[i];
        for (int j = 0; j < 8; j++) {
            if (crc & 0x80)
                crc = (crc << 1) ^ 0x07;
            else
                crc <<= 1;
        }
    }
    eep_data[7] = crc;
}

void EEP_init(void)
{
    eep_compute_checksum();
}

int8_t EEP_read(uint32_t addr, uint8_t *data, uint16_t size)
{
    if ((addr + size) <= EEP_DATA_SIZE) {
        memcpy(data, ((uint8_t *)eep_data) + addr, size);
        return 0;
    }
    memset(data, 0xFF, size);
    return -1;
}

int8_t EEP_write(uint32_t addr, uint8_t *data, uint16_t size)
{
    if ((addr + size) <= EEP_DATA_SIZE) {
        memcpy(((uint8_t *)eep_data) + addr, data, size);
        return 0;
    }
    return -1;
}
