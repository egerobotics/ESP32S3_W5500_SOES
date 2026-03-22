/*
 * Compiler abstraction for SOES on ESP32 (Xtensa GCC)
 */

#ifndef CC_H
#define CC_H

#ifdef __cplusplus
extern "C" {
#endif

#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <inttypes.h>

#ifndef MIN
#define MIN(a,b) (((a)<(b))?(a):(b))
#endif

#ifndef MAX
#define MAX(a,b) (((a)>(b))?(a):(b))
#endif

#define CC_PACKED_BEGIN
#define CC_PACKED_END
#define CC_PACKED       __attribute__((packed))
#define CC_ALIGNED(n)   __attribute__((aligned (n)))

#define CC_ASSERT(exp)  assert(exp)
#define CC_STATIC_ASSERT(exp, msg) _Static_assert(exp, msg)

#define CC_DEPRECATED   __attribute__((deprecated))

#define CC_SWAP32(x) __builtin_bswap32(x)
#define CC_SWAP16(x) __builtin_bswap16(x)

#define CC_ATOMIC_SET(var,val)   __atomic_store_n(&var,val,__ATOMIC_SEQ_CST)
#define CC_ATOMIC_GET(var)       __atomic_load_n(&var,__ATOMIC_SEQ_CST)
#define CC_ATOMIC_ADD(var,val)   __atomic_add_fetch(&var,val,__ATOMIC_SEQ_CST)
#define CC_ATOMIC_SUB(var,val)   __atomic_sub_fetch(&var,val,__ATOMIC_SEQ_CST)
#define CC_ATOMIC_AND(var,val)   __atomic_and_fetch(&var,val,__ATOMIC_SEQ_CST)
#define CC_ATOMIC_OR(var,val)    __atomic_or_fetch(&var,val,__ATOMIC_SEQ_CST)

/* ESP32-S3 is little endian */
#define EC_LITTLE_ENDIAN
#define htoes(x) ((uint16_t)(x))
#define htoel(x) ((uint32_t)(x))
#define etohs(x) htoes(x)
#define etohl(x) htoel(x)

#ifdef ESC_DEBUG
#include <stdio.h>
#define DPRINT(...) printf("soes: " __VA_ARGS__)
#else
#define DPRINT(...)
#endif

#ifdef __cplusplus
}
#endif

#endif /* CC_H */
