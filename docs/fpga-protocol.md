# Versioned MCU–FPGA protocol

Protocol 1 uses mode 0, MSB first, eight bits per byte, one CS frame per command, big-endian fields and CRC-16/CCITT-FALSE (initial FFFF, polynomial 1021, no reflection, no final XOR). The default SPI rate is 250 kHz. The diagnostic sweep is opt-in.

| Command | Frame or response |
|---|---|
| INFO 10 | Seven bytes. Response from byte offset 2 is A5, 5A, version, slot count, capability flags. Bit 0 identifies resident arithmetic; bit 1 identifies the 24 MHz SPI front end. |
| LOAD 11 | Command, sequence, slot and domain, count (0100), 512 coefficient bytes, CRC over all preceding bytes. Bit 7 of the slot byte declares NTT-domain input. |
| RUN 12 | Command, sequence, operation, destination, input A, input B, CRC. Operations 1 and 2 are forward and inverse in-place transforms. Operations 3, 4 and 5 are base-case multiply, add and multiply-accumulate. |
| STATUS 13 | Six bytes. Response from offset 2 is A5, sequence, flags, error. Flags are DONE, BUSY, ANY_VALID, SCRUB in bits 0–3. Errors are frame/CRC (1), busy (2), operand/range (3), or invalid operation/domain (4). |
| READ 14 | 518 bytes. Send command, current sequence, slot, then dummy bytes. Response is A5 at offset 3 when accepted, 512 coefficient bytes and their CRC. |
| RESET 15 | Command, sequence and CRC. Aborts execution, invalidates operands and scrubs the coefficient memory. Poll until SCRUB clears. |

Mutating frames commit on deselection after their exact byte count, including CRC. A valid LOAD makes the slot available. Complete words from a truncated LOAD can be in memory, but its target is invalidated and cannot be used or read. RUN invalidates its destination until completion. Reads are refused during computation, scrub, or when the slot is invalid. The MCU owns the entire exchange, validates sequence and status, verifies readback CRC and range, and scrubs once at the end of the exchange. On failure it preserves the caller's input for software fallback and disables offload if recovery also fails. The CRC is for accidental corruption on the trusted board link.

The synthesizable legacy module is preserved for regression comparison. The board build selects the versioned path and refuses to operate on legacy framing.

The four-slot image uses parity over all eight coefficient index bits to distribute a butterfly pair across two EBRs. An in-place transform has one slot owner. ADD requires matching source domains. Multiply and multiply-accumulate require NTT-domain sources. Multiply-accumulate also requires a valid NTT-domain destination. Reads and writes within a pair are sequenced, so a destination may alias an input. RESET clears all slots.

The optional resident wolfSSL profile replaces ML-KEM-768 K-PKE decryption step 6 on the portable C path. It loads one secret NTT polynomial and one normal ciphertext polynomial per vector component, transforms the latter in place, and accumulates the three products into a third slot. It inverts that slot and returns one normal-domain polynomial. The isolated transform hook has a separate Montgomery conversion. In the fused call, the software pointwise inverse Montgomery factor and the inverse-transform Montgomery factor cancel. On error the hook publishes no output, permitting wolfSSL to run the complete software expression on the original operands.
