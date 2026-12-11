/*
 * Minimal type shim so the driver's Michael MIC translation unit can be
 * compiled and exercised on the host. Only the types rtw_mic.c needs.
 */
#ifndef __TEST_DRV_TYPES_H_
#define __TEST_DRV_TYPES_H_

#include <stdint.h>
#include <stddef.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t  s32;

#endif /* __TEST_DRV_TYPES_H_ */
