/* src/native/wasm/shim_helpers.h — the SDK shim's (sdk_shim.c) packet and
 * GTE helpers, kept free of PsyZ's headers so native/tests can test
 * it (shim_helpers_test.c). */

#ifndef OPEN_SPYRO_SHIM_HELPERS_H
#define OPEN_SPYRO_SHIM_HELPERS_H

/* Clears the bits above the E1 bits 0-8 in the texpage halfword of every
   textured polygon in a GPU packet of `len` words. Stops at the first command
   whose length it does not know. */
void shim_mask_poly_tpages(unsigned long *cmd, unsigned int len);

/* out = m0 * m1 (4.12 fixed point), as the GTE's MulMatrix0 computes it: each
   product sum shifted right by 12 and saturated to 16 bits. out may be m0 or
   m1. */
void shim_mul_matrix0(short m0[3][3], short m1[3][3], short out[3][3]);

#endif
