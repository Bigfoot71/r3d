/* fsr.glsl -- Includes AMD FidelityFX FSR 1 headers
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

// The FSR headers are kept unmodified, only the 32-bit path is used.
// Define FSR_EASU_F or FSR_RCAS_F and the matching input callbacks before including this file.

#define A_GPU 1
#define A_GLSL 1

/* === GLSL 4.x functions used by ffx_a.h, unavailable in GLSL 330 === */

uint FSR_PackHalf(float v)
{
    uint x = floatBitsToUint(v);
    uint s = (x >> 16) & 0x8000u;
    int e = int((x >> 23) & 0xFFu) - 112;
    uint m = x & 0x7FFFFFu;

    if (e <= 0) return s;                                       // Underflow, flushed to zero
    if (e >= 31) return s | ((e == 143 && m != 0u) ? 0x7E00u : 0x7C00u); // Overflow or NaN

    return (s | (uint(e) << 10) | (m >> 13)) + ((m >> 12) & 1u); // Round, may carry to infinity
}

float FSR_UnpackHalf(uint h)
{
    uint s = (h & 0x8000u) << 16;
    uint e = (h >> 10) & 0x1Fu;
    uint m = h & 0x3FFu;

    if (e == 0u) return uintBitsToFloat(s) + float(m) * exp2(-24.0) * (s != 0u ? -1.0 : 1.0);
    if (e == 31u) return uintBitsToFloat(s | 0x7F800000u | (m << 13));

    return uintBitsToFloat(s | ((e + 112u) << 23) | (m << 13));
}

uint FSR_PackHalf2x16(vec2 v)
{
    return FSR_PackHalf(v.x) | (FSR_PackHalf(v.y) << 16);
}

vec2 FSR_UnpackHalf2x16(uint v)
{
    return vec2(FSR_UnpackHalf(v & 0xFFFFu), FSR_UnpackHalf(v >> 16));
}

uint FSR_BitMask(int bits)
{
    return (bits >= 32) ? 0xFFFFFFFFu : ((1u << uint(bits)) - 1u);
}

uint FSR_BitfieldExtract(uint value, int offset, int bits)
{
    return (value >> uint(offset)) & FSR_BitMask(bits);
}

uint FSR_BitfieldInsert(uint base, uint insert, int offset, int bits)
{
    uint mask = FSR_BitMask(bits) << uint(offset);
    return (base & ~mask) | ((insert << uint(offset)) & mask);
}

#define packHalf2x16 FSR_PackHalf2x16
#define unpackHalf2x16 FSR_UnpackHalf2x16
#define bitfieldExtract FSR_BitfieldExtract
#define bitfieldInsert FSR_BitfieldInsert

/* === FSR === */

#include "../../external/ffx_a.h"
#include "../../external/ffx_fsr1.h"

#undef packHalf2x16
#undef unpackHalf2x16
#undef bitfieldExtract
#undef bitfieldInsert
