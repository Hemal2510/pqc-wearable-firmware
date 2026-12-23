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
    uint64_t wait_ns, readback_ns, decode_ns, cleanup_ns;
    uint64_t commands_ns[6];
    uint64_t bytes;
    uint32_t frames, status_frames, completed, errors, recoveries;
    uint32_t operations[6];
};

int fpga_bridge_init(void);
int fpga_bridge_set_frequency(uint32_t hz);
int fpga_transform_poly(const uint16_t *in, uint16_t *out, enum fpga_transform op);
/* Three-vector dot product in the ML-KEM-768 K-PKE decrypt path.
 * secret_ntt is in the FIPS NTT domain. coeffs and out are normal coefficients.
 */
int fpga_dot_inverse(const int16_t *secret_ntt, const int16_t *coeffs, uint16_t *out);
void fpga_stats_reset(void);
struct fpga_stats fpga_stats_get(void);
void fpga_clear(void *address, unsigned int length);

#endif
