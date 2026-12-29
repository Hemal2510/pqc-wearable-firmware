# All 27 MCU experiment commands

Read the [bench runbook](../../measurement/MCU_BENCH_RUNBOOK.md) before flashing or wiring. The example commands use 3.0 V. Substitute the measured DUT voltage and use a fresh run ID for each capture.

| ID | Purpose | Profile | Op | D2 count | Capture after power-on |
|---|---|---|---:|---:|---:|
| E00 | Empty gate and settled idle | primitive | 0 | 30 | 12 s |
| E01 | ML-KEM key generation | primitive | 1 | 60 | 45 s |
| E02 | ML-KEM public-key import | primitive | 2 | 60 | 30 s |
| E03 | ML-KEM encapsulation | primitive | 3 | 60 | 30 s |
| E04 | ML-KEM decapsulation | primitive | 4 | 60 | 30 s |
| E05 | ML-DSA initialization | primitive | 5 | 60 | 30 s |
| E06 | ML-DSA key generation | primitive | 6 | 60 | 75 s |
| E07 | ML-DSA signing | primitive | 7 | 150 | 75 s |
| E08 | ML-DSA verification | primitive | 8 | 60 | 45 s |
| E09 | HKDF | primitive | 9 | 60 | 30 s |
| E10 | ChaCha20-Poly1305 encryption | primitive | 10 | 60 | 30 s |
| E11 | ChaCha20-Poly1305 decryption | primitive | 11 | 60 | 30 s |
| E12 | RNG initialization | primitive | 12 | 60 | 45 s |
| E13 | Steady RNG | primitive | 13 | 60 | 30 s |
| E14 | Hardware entropy API | primitive | 14 | 60 | 30 s |
| E15 | DRBG reseed | primitive | 15 | 60 | 30 s |
| E16 | Resident ML-KEM matrix expansion | resident-kem | 16 | 60 | 30 s |
| E17 | Isolated report pipeline | primitive | 17 | 75 | 90 s |
| R01 | Library cache flag only | kem-library | 3 | 60 | 30 s |
| R02 | Imported public matrix | resident-kem | 3 | 60 | 30 s |
| R03 | Signer public matrix | resident-dsa | 7 | 150 | 75 s |
| R04 | Combined residency | resident-both | 17 | 75 | 90 s |
| O01 | Thumb-2 versus C | thumb2 | 3 | 60 | 30 s |
| O02 | 128 MHz versus default clock | cpu128 | 3 | 60 | 30 s |
| O03 | Speed versus default compiler optimization | speed | 3 | 60 | 30 s |
| O04 | Local ISR-table control | lto-control | 3 | 60 | 30 s |
| O05 | LTO with local ISR tables | lto | 3 | 60 | 30 s |

### E00

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 0 -Iterations 30 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op0-n30-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E00 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E00 r01 --voltage 3.0
```

### E01

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 1 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op1-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E01 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E01 r01 --voltage 3.0
```

### E02

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 2 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op2-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E02 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E02 r01 --voltage 3.0
```

### E03

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 3 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op3-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E03 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E03 r01 --voltage 3.0
```

### E04

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 4 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op4-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E04 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E04 r01 --voltage 3.0
```

### E05

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 5 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op5-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E05 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E05 r01 --voltage 3.0
```

### E06

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 6 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op6-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E06 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E06 r01 --voltage 3.0
```

### E07

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 7 -Iterations 150 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op7-n150-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E07 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E07 r01 --voltage 3.0
```

### E08

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 8 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op8-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E08 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E08 r01 --voltage 3.0
```

### E09

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 9 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op9-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E09 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E09 r01 --voltage 3.0
```

### E10

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 10 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op10-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E10 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E10 r01 --voltage 3.0
```

### E11

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 11 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op11-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E11 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E11 r01 --voltage 3.0
```

### E12

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 12 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op12-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E12 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E12 r01 --voltage 3.0
```

### E13

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 13 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op13-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E13 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E13 r01 --voltage 3.0
```

### E14

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 14 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op14-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E14 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E14 r01 --voltage 3.0
```

### E15

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 15 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op15-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E15 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E15 r01 --voltage 3.0
```

### E16

```powershell
.\measurement\build_profile.ps1 -Profile resident-kem -Operation 16 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/resident-kem-op16-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E16 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E16 r01 --voltage 3.0
```

### E17

```powershell
.\measurement\build_profile.ps1 -Profile primitive -Operation 17 -Iterations 75 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/primitive-op17-n75-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture E17 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze E17 r01 --voltage 3.0
```

### R01

```powershell
.\measurement\build_profile.ps1 -Profile kem-library -Operation 3 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/kem-library-op3-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture R01 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze R01 r01 --voltage 3.0
```

### R02

```powershell
.\measurement\build_profile.ps1 -Profile resident-kem -Operation 3 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/resident-kem-op3-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture R02 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze R02 r01 --voltage 3.0
```

### R03

```powershell
.\measurement\build_profile.ps1 -Profile resident-dsa -Operation 7 -Iterations 150 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/resident-dsa-op7-n150-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture R03 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze R03 r01 --voltage 3.0
```

### R04

```powershell
.\measurement\build_profile.ps1 -Profile resident-both -Operation 17 -Iterations 75 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/resident-both-op17-n75-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture R04 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze R04 r01 --voltage 3.0
```

### O01

```powershell
.\measurement\build_profile.ps1 -Profile thumb2 -Operation 3 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/thumb2-op3-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture O01 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze O01 r01 --voltage 3.0
```

### O02

```powershell
.\measurement\build_profile.ps1 -Profile cpu128 -Operation 3 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/cpu128-op3-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture O02 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze O02 r01 --voltage 3.0
```

### O03

```powershell
.\measurement\build_profile.ps1 -Profile speed -Operation 3 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/speed-op3-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture O03 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze O03 r01 --voltage 3.0
```

### O04

```powershell
.\measurement\build_profile.ps1 -Profile lto-control -Operation 3 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/lto-control-op3-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture O04 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze O04 r01 --voltage 3.0
```

### O05

```powershell
.\measurement\build_profile.ps1 -Profile lto -Operation 3 -Iterations 60 -Warmup 0 -IdleMs 100
west flash -d build/research-matrix/lto-op3-n60-w0-idle100
# Disconnect programming power and restore measurement wiring before capture.
py -3.12 measurement/mcu_bench_session.py capture O05 r01 --port $Port --voltage 3.0 --hardware $Hardware --confirm-wiring
py -3.12 measurement/mcu_bench_session.py analyze O05 r01 --voltage 3.0
```
