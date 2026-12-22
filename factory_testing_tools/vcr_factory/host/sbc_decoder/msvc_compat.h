/* Build the unmodified libsbc 1.3 generic C implementation on MSVC/x64. */
#pragma once
#include <BaseTsd.h>
#include <stdint.h>
#include <stddef.h>
typedef SSIZE_T ssize_t;
#define __LITTLE_ENDIAN 1234
#define __BIG_ENDIAN 4321
#define __BYTE_ORDER __LITTLE_ENDIAN
/* GCC visibility and packed declarations; the affected A2DP struct contains
 * only uint8_t members, so MSVC already gives it byte alignment. */
#define __attribute__(x)
