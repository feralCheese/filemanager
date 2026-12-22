// Host-test stub of Amiga exec/types.h.
#pragma once
#include <stdint.h>
typedef uint8_t UBYTE;
typedef uint16_t UWORD;
typedef uint32_t ULONG;
typedef int8_t BYTE;
typedef int16_t WORD;
typedef int32_t LONG;
typedef void *APTR;
typedef char *STRPTR;
typedef short BOOL;
#ifndef NULL
#define NULL ((void *)0)
#endif
