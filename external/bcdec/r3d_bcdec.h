/* r3d_bcdec.h -- bcdec with prefixed symbols
 *
 * The functions are renamed to avoid any conflict with another copy of bcdec in the program.
 * Always include this file instead of bcdec.h.
 */

#ifndef R3D_BCDEC_H
#define R3D_BCDEC_H

#define bcdec_bc1        r3d_bcdec_bc1
#define bcdec_bc2        r3d_bcdec_bc2
#define bcdec_bc3        r3d_bcdec_bc3
#define bcdec_bc4        r3d_bcdec_bc4
#define bcdec_bc5        r3d_bcdec_bc5
#define bcdec_bc6h_half  r3d_bcdec_bc6h_half
#define bcdec_bc6h_float r3d_bcdec_bc6h_float
#define bcdec_bc7        r3d_bcdec_bc7

#include "./bcdec.h"

#endif // R3D_BCDEC_H
