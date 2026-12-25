# Resident encapsulation benchmark protocol

All profiles use mode 0 and the MCU requests 4 MHz after a 250 kHz boot probe. Mutating frames and result payloads use CRC-16/CCITT-FALSE. B2 retains protocol 1. B3/B4 accept only version 2 and B5 accepts only version 3. INFO reports 19 slots for versions 2 and 3. The version 3 capability bit is bit 3.

| Command | Length | Versions | Purpose |
|---|---:|---|---|
| LOAD_PACKED 0x17 | 391 | 2, 3 | Header as LOAD plus 384 coefficient bytes and CRC. Each pair occupies a low byte, a mixed byte containing the upper four bits of a and lower four bits of b, then the upper eight bits of b. Each coefficient must be below 3329. |
| RUN 0x12, op 6 | 8 | 2 | Requires normal slots 0–2 and NTT-domain slots 7–18. Runs 3 NTTs, 12 products/MACs and 4 inverse NTTs. Marks only output slots 3–6 as readable work data. |
| READ_PACKED 0x18 | 390 | 2 | Request, correlated sequence, slot, marker, 384-byte payload and CRC. |
| LOAD_HASH 0x19 | 36 | 3 | Command, sequence, 32-byte public-key hash, CRC. The hash commits only when all 12 public polynomials are valid in the NTT domain. A subsequent public upload invalidates the hash. |
| ENCAP 0x1A | 36 | 3 | Command, sequence, 32 bytes from the MCU RNG, CRC. Executes G, seven SHAKE256/CBD samplers, the polynomial schedule and ciphertext compression. Requires a committed public hash and completed previous cleanup. |
| READ_ENCAP 0x1B | 1,126 | 3 | Command, correlated sequence, reserved zero, marker, 1,088 bytes ciphertext, 32 bytes shared secret and CRC over the 1,120-byte payload. |
| CLEAN 0x16 | 4 | 2, 3 | Invalidates and physically overwrites all seven work slots. In version 3 it also clears the response RAM, error RAM, sponge and ephemeral registers. It preserves the validated public operands and hash. |
| RESET 0x15 | 4 | 1–3 | Aborts work, clears the public identity and state, invalidates all slots and initiates full scrub. Verify completion through STATUS. |

STATUS remains six bytes. The MCU correlates terminal status to the active sequence, checks the result CRC and publishes outputs only after CLEAN or RESET succeeds. Following a failed command, the MCU attempts a bounded RESET and invalidates its public-cache record. If recovery fails, the bridge stops using the FPGA for later jobs. The caller can fall back to the pinned MCU KEM on the same fresh logical request. A failed frame leaves wolfSSL's output buffers untouched until fallback.

B3 uploads all public operands for every candidate call. B4 keeps them resident and moves four packed inverse products per warm call. B5 keeps the same operands plus the public-key hash and moves only standard random/result byte strings per warm call. All three use the same row order for public operands: the nine polynomials of the transposed matrix, then three decoded public-key polynomials. The MCU imports and validates the key and prepares this public data during initial setup or authorized replacement. The FPGA checks canonical coefficients, domain and completeness during provisioning. A trusted MCU and board link are prerequisites. The CRC covers accidental corruption. The public key is bound to the host's pinned key via the import/hash code and host ownership. The host remains responsible for authenticating the peer and generating the public matrix at cold load.

The research transport shares secret values with the trusted FPGA. Production requires an explicit physical trust decision, authenticated provisioning and validated integration with the wearable policy. The version 2 and version 3 profiles boot directly into benchmarks. Normal sensor reporting continues to use its existing application entry point.
