#ifndef NTT_ACCELERATOR_H
#define NTT_ACCELERATOR_H

#include <stdint.h>

/* ─── Kyber NTT Parameters ───────────────── */
#define NTT_N           256    /* polynomial degree */
#define NTT_Q           3329   /* Kyber prime modulus */
#define NTT_COEFF_SIZE  2      /* bytes per coefficient */
#define NTT_DATA_SIZE   (NTT_N * NTT_COEFF_SIZE)  /* 512 bytes */

/* ─── Functions ──────────────────────────── */
int ntt_accelerator_init(void);
int ntt_compute(const uint16_t *poly_in,
                uint16_t       *poly_out);

#endif