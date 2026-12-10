/* host shim for Taixin typesdef.h */
#ifndef _TYPESDEF_H_
#define _TYPESDEF_H_
#include <stdint.h>
#include <stddef.h>
typedef int8_t int8; typedef uint8_t uint8; typedef int16_t int16; typedef uint16_t uint16;
typedef int32_t int32; typedef uint32_t uint32; typedef int64_t int64; typedef uint64_t uint64;
#define RET_OK 0
#define RET_ERR -1
#define __REV16(x) __builtin_bswap16(x)
#define __REV(x)   __builtin_bswap32(x)
#endif
