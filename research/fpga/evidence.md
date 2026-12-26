# Physical evidence inventory

The experimenter reported PASS for all seven profiles and approximate warm latency of 7.283 ms for B5 and 7.53 ms for the optimized MCU. The raw UART data are pending. The archive contains exact flash artifacts, generated configs, devicetree, routing evidence and offline logs. Its SHA256SUMS.txt authenticates the local copies against each other. Physical linkage to a specific run still requires its capture manifest.

Please provide the complete, unedited 115200 baud serial capture for each profile, from boot through the PASS/FAIL line. Use one file per boot, including failed attempts if available. Suggested first filenames are:

| Profile | First capture needed |
|---|---|
| B0 | uart/B0/boot-01.log |
| B1-size | uart/B1-size/boot-01.log |
| B1-speed | uart/B1-speed/boot-01.log |
| B2 | uart/B2/boot-01.log |
| B3 | uart/B3/boot-01.log |
| B4 | uart/B4/boot-01.log |
| B5 | uart/B5/boot-01.log |

Use uart/<profile>/run-metadata.csv for the matching boot identifiers, timestamps/timezone, probe and board identifiers/revisions, app/network/FPGA SHA-256, power/reset history, requested/observed clock and key trial ordering. Include the exact trial-selection and aggregation rule behind each reported headline. If available, provide analyzer exports for CS, SCLK and BUSY under the matching profile, named by boot identifier. Include the original Experiment 2 sweep and original Experiment 1–7 UART files separately if recovering the older bench series.
