# FPGA optimization log (branch: fpga-optimization)

Baseline = tag `opt-baseline` (fpga-spi-bringup, cbcb085). SPI 250 kHz, per-coefficient frames.

| Step | Change | SPI Hz | poly write | poly read | NTT core+poll | keygen | encaps | decaps | NTT/INTT calls | Notes |
|------|--------|--------|-----------|-----------|---------------|--------|--------|--------|----------------|-------|
| 0 | baseline (per-coeff) | 250k | ~47 ms | ~47 ms | ~0.3 ms | 293 ms | 678 ms | 1062 ms | 12/9 | software ref: NTT 607 us, keygen/encaps/decaps 13/17/21 ms |
| 1 | burst SPI | 250k | | | | | | | | |
| 2 | SPI clock sweep | | | | | | | | | |
| 3 | DMA / async, MCU sleeps | | | | | | | | | |
| 4 | pipeline (ping-pong, full duplex) | | | | | | | | | |
