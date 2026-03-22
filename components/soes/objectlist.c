/*
 * EtherCAT Object Dictionary
 * 3x Digital Input + 3x Digital Output
 */

#include "esc_coe.h"
#include "utypes.h"

extern _Objects Obj;

/* 0x1000: Device Type */
static const _objd obj1000[] = {
    { 0, DTYPE_UNSIGNED32, 32, ATYPE_RO, "Device Type", 0x00001389, NULL },
};

/* 0x1008: Device Name */
static const char device_name[] = "ESP32S3_SOES_W5500";
static const _objd obj1008[] = {
    { 0, DTYPE_VISIBLE_STRING, sizeof(device_name) * 8, ATYPE_RO, "Device Name", 0, (void *)device_name },
};

/* 0x1009: Hardware Version */
static const char hw_version[] = "1.0";
static const _objd obj1009[] = {
    { 0, DTYPE_VISIBLE_STRING, sizeof(hw_version) * 8, ATYPE_RO, "Hardware Version", 0, (void *)hw_version },
};

/* 0x100A: Software Version */
static const char sw_version[] = "1.0";
static const _objd obj100A[] = {
    { 0, DTYPE_VISIBLE_STRING, sizeof(sw_version) * 8, ATYPE_RO, "Software Version", 0, (void *)sw_version },
};

/* 0x1018: Identity Object */
static const uint32_t vendor_id = 0x00000001;
static const uint32_t product_code = 0x00005332;
static const uint32_t revision_number = 0x00000002;
static const _objd obj1018[] = {
    { 0, DTYPE_UNSIGNED8,  8,  ATYPE_RO, "Max SubIndex", 3, NULL },
    { 1, DTYPE_UNSIGNED32, 32, ATYPE_RO, "Vendor ID",       0, (void *)&vendor_id },
    { 2, DTYPE_UNSIGNED32, 32, ATYPE_RO, "Product Code",    0, (void *)&product_code },
    { 3, DTYPE_UNSIGNED32, 32, ATYPE_RO, "Revision Number", 0, (void *)&revision_number },
};

/* 0x1600: RxPDO Mapping (Outputs: Master -> Slave) */
static const _objd obj1600[] = {
    { 0, DTYPE_UNSIGNED8,  8,  ATYPE_RO, "Max SubIndex", 3, NULL },
    { 1, DTYPE_UNSIGNED32, 32, ATYPE_RO, "Mapping 1", 0x70000108, NULL },  /* 0x7000:01, 8 bits */
    { 2, DTYPE_UNSIGNED32, 32, ATYPE_RO, "Mapping 2", 0x70000208, NULL },  /* 0x7000:02, 8 bits */
    { 3, DTYPE_UNSIGNED32, 32, ATYPE_RO, "Mapping 3", 0x70000308, NULL },  /* 0x7000:03, 8 bits */
};

/* 0x1A00: TxPDO Mapping (Inputs: Slave -> Master) */
static const _objd obj1A00[] = {
    { 0, DTYPE_UNSIGNED8,  8,  ATYPE_RO, "Max SubIndex", 3, NULL },
    { 1, DTYPE_UNSIGNED32, 32, ATYPE_RO, "Mapping 1", 0x60000108, NULL },  /* 0x6000:01, 8 bits */
    { 2, DTYPE_UNSIGNED32, 32, ATYPE_RO, "Mapping 2", 0x60000208, NULL },  /* 0x6000:02, 8 bits */
    { 3, DTYPE_UNSIGNED32, 32, ATYPE_RO, "Mapping 3", 0x60000308, NULL },  /* 0x6000:03, 8 bits */
};

/* 0x1C12: SM2 PDO Assignment (RxPDO) */
static const _objd obj1C12[] = {
    { 0, DTYPE_UNSIGNED8,  8,  ATYPE_RO, "Max SubIndex", 1, NULL },
    { 1, DTYPE_UNSIGNED16, 16, ATYPE_RO, "PDO Mapping", 0x1600, NULL },
};

/* 0x1C13: SM3 PDO Assignment (TxPDO) */
static const _objd obj1C13[] = {
    { 0, DTYPE_UNSIGNED8,  8,  ATYPE_RO, "Max SubIndex", 1, NULL },
    { 1, DTYPE_UNSIGNED16, 16, ATYPE_RO, "PDO Mapping", 0x1A00, NULL },
};

/* 0x6000: TxPDO - Digital Inputs (Slave -> Master) */
static const _objd obj6000[] = {
    { 0, DTYPE_UNSIGNED8, 8, ATYPE_RO,              "Max SubIndex", 3, NULL },
    { 1, DTYPE_UNSIGNED8, 8, ATYPE_RO | ATYPE_TXPDO, "DIN1 (GPIO1)", 0, &Obj.TxPDO.din1 },
    { 2, DTYPE_UNSIGNED8, 8, ATYPE_RO | ATYPE_TXPDO, "DIN2 (GPIO2)", 0, &Obj.TxPDO.din2 },
    { 3, DTYPE_UNSIGNED8, 8, ATYPE_RO | ATYPE_TXPDO, "DIN3 (GPIO4)", 0, &Obj.TxPDO.din3 },
};

/* 0x7000: RxPDO - Digital Outputs (Master -> Slave) */
static const _objd obj7000[] = {
    { 0, DTYPE_UNSIGNED8, 8, ATYPE_RO,              "Max SubIndex", 3, NULL },
    { 1, DTYPE_UNSIGNED8, 8, ATYPE_RW | ATYPE_RXPDO, "DOUT1 (GPIO5)", 0, &Obj.RxPDO.dout1 },
    { 2, DTYPE_UNSIGNED8, 8, ATYPE_RW | ATYPE_RXPDO, "DOUT2 (GPIO6)", 0, &Obj.RxPDO.dout2 },
    { 3, DTYPE_UNSIGNED8, 8, ATYPE_RW | ATYPE_RXPDO, "DOUT3 (GPIO7)", 0, &Obj.RxPDO.dout3 },
};

/* Object dictionary */
const _objectlist SDOobjects[] = {
    { 0x1000, OTYPE_VAR,    0, 0, "Device Type",       obj1000 },
    { 0x1008, OTYPE_VAR,    0, 0, "Device Name",       obj1008 },
    { 0x1009, OTYPE_VAR,    0, 0, "Hardware Version",   obj1009 },
    { 0x100A, OTYPE_VAR,    0, 0, "Software Version",   obj100A },
    { 0x1018, OTYPE_RECORD, 3, 0, "Identity Object",    obj1018 },
    { 0x1600, OTYPE_RECORD, 3, 0, "RxPDO Mapping",      obj1600 },
    { 0x1A00, OTYPE_RECORD, 3, 0, "TxPDO Mapping",      obj1A00 },
    { 0x1C12, OTYPE_RECORD, 1, 0, "SM2 PDO Assignment", obj1C12 },
    { 0x1C13, OTYPE_RECORD, 1, 0, "SM3 PDO Assignment", obj1C13 },
    { 0x6000, OTYPE_RECORD, 3, 0, "Digital Inputs",     obj6000 },
    { 0x7000, OTYPE_RECORD, 3, 0, "Digital Outputs",    obj7000 },
    { 0xFFFF, 0xFF,         0, 0, NULL,                  NULL },
};
