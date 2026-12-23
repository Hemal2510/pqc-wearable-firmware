#ifndef FPGA_TIMING_H
#define FPGA_TIMING_H

#include <stdint.h>

typedef uint32_t fpga_timestamp_t;

int fpga_timing_init(void);
fpga_timestamp_t fpga_now(void);
uint64_t fpga_elapsed_ns(fpga_timestamp_t begin);

#endif
