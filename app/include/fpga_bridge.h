#ifndef FPGA_BRIDGE_H
#define FPGA_BRIDGE_H

#include <stdbool.h>
#include <stdint.h>

#define FPGA_NUM_COEFFS 256

enum fpga_transform {
    FPGA_FORWARD = 1,
    FPGA_INVERSE = 2,
    FPGA_ROUNDTRIP = 3,
};

struct fpga_stats {
    uint64_t prepare_ns, spi_ns, upload_ns, command_ns, accept_status_ns;
    uint64_t load_ack_ns, wait_ns, readback_ns, decode_ns, cleanup_ns, commit_ns;
    uint64_t commands_ns[8];
    uint64_t bytes;
    uint32_t frames, status_frames, completed, errors, recoveries;
    uint32_t full_attempts, resident_hits, resident_loads;
    uint32_t operations[8];
};

int fpga_bridge_init(void);
int fpga_bridge_set_frequency(uint32_t hz);
int fpga_transform_poly(const uint16_t *in, uint16_t *out, enum fpga_transform op);
int fpga_transform_wolfssl(int16_t *poly, bool inverse);
int fpga_matrix_inverse(const int16_t *matrix, const int16_t *public_vector,
                        const int16_t *noise, const uint8_t digest[32],
                        const int16_t *e1, const int16_t *e2, const int16_t *message,
                        int16_t *u, int16_t *v);
int fpga_full_encapsulate(const int16_t *matrix, const int16_t *public_vector,
                         const uint8_t digest[32], const uint8_t random[32],
                         uint8_t ciphertext[1088], uint8_t secret[32]);
/* Three-vector dot product in the ML-KEM-768 K-PKE decrypt path.
 * secret_ntt is in the FIPS NTT domain. coeffs and out are normal coefficients.
 */
int fpga_dot_inverse(const int16_t *secret_ntt, const int16_t *coeffs, uint16_t *out);
void fpga_stats_reset(void);
struct fpga_stats fpga_stats_get(void);
void fpga_clear(void *address, unsigned int length);

#endif
