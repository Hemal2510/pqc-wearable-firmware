#ifndef FPGA_MLKEM_HOOK_H
#define FPGA_MLKEM_HOOK_H

#include <stdint.h>

void fpga_mlkem_set_enabled(int on);
int fpga_mlkem_enabled(void);
int fpga_mlkem_matrix_enabled(void);
struct fpga_hook_time {
    uint64_t total_ns, prepare_ns, post_ns;
};

struct fpga_hook_time fpga_mlkem_get_time(void);
void fpga_mlkem_reset_time(void);
extern uint32_t g_fpga_ntt_calls, g_fpga_intt_calls, g_fpga_fallbacks, g_fpga_dot_calls;

#endif
