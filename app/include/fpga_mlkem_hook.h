#ifndef FPGA_MLKEM_HOOK_H
#define FPGA_MLKEM_HOOK_H

#include <stdint.h>

void fpga_mlkem_set_enabled(int on);
int fpga_mlkem_enabled(void);
extern uint32_t g_fpga_ntt_calls, g_fpga_intt_calls, g_fpga_fallbacks, g_fpga_dot_calls;

#endif
