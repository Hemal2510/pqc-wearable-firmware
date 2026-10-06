#ifndef NTT_ACCELERATOR_H
#define NTT_ACCELERATOR_H

#include <stdint.h>

/* ---- ML-KEM (FIPS 203) NTT parameters ------------------------------ */
#define NTT_N           256    /* polynomial degree */
#define NTT_Q           3329   /* ML-KEM prime modulus */
#define NTT_COEFF_SIZE  2      /* bytes per coefficient */
#define NTT_DATA_SIZE   (NTT_N * NTT_COEFF_SIZE)

/* ---- Functions ------------------------------------------------------- */
int  ntt_accelerator_init(void);

/* NTT on the FPGA (loads 256 coefficients, starts, waits, reads back) */
int  ntt_compute(const uint16_t *poly_in, uint16_t *poly_out);

/* Forward NTT then inverse NTT, both inside the FPGA: the data is loaded once, never
 * leaves the FPGA in between, and is read back once. The result must equal the input.
 * Needs the v4 bitstream (inverse command and the DONE-flag fix). */
int  ntt_roundtrip(const uint16_t *poly_in, uint16_t *poly_out);

/* The same NTT in software, straight from FIPS 203 Algorithm 9.
 * Used as the reference to check the FPGA, and as the baseline for timing. */
void ntt_reference(const uint16_t *poly_in, uint16_t *poly_out);

#endif
