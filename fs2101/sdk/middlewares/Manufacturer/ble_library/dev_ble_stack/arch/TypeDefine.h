/**
 * @file TypeDefine.c
 
  *
  */

#ifndef __TYPES_H__
#define __TYPES_H__

//------------------------------------------------------------------
//                        Headers
//------------------------------------------------------------------
#include "core_cm0.h"
//------------------------------------------------------------------
//                        Definitions
//------------------------------------------------------------------
#define    FALSE       0
#define    TRUE        1

//#define NULL        0

#define REG8(addr)          (*(volatile UINT8 *) (addr))
#define REG16(addr)          (*(volatile UINT16 *)(addr))
#define REG32(addr)          (*(volatile UINT32 *)(addr))

//------------------------------------------------------------------
//                        TypeDefs
//------------------------------------------------------------------
typedef    unsigned char     UINT8;    ///<unsigned char
typedef    signed char       INT8;    ///< char

typedef    unsigned short    UINT16;    ///<unsigned char
typedef    signed short      INT16;    ///<short

typedef unsigned int      UINT32;    ///<unsigned int
typedef    signed int        INT32;    ///<int

typedef unsigned char     BOOL;    ///<BOOL

typedef unsigned int      U32;
typedef unsigned short    U16;
typedef unsigned char     U8;
typedef signed short      S16;
typedef signed int        S32;
typedef signed char       S8;
typedef unsigned long long    U64;

//typedef unsigned char     uint8_t;
//typedef unsigned short    uint16_t;
//typedef unsigned int      uint32_t;

//------------------------------------------------------------------
//                        Exported variables
//------------------------------------------------------------------

//------------------------------------------------------------------
//                        Exported functions
//------------------------------------------------------------------

#endif
