Target: qemu. Commit d87215e335b2 with uncommitted changes. 140/140 runs done, 0 failed.

| Id | Criterion | Verdict | Detail |
|---|---|---|---|
| B0 | Every planned run ends with a valid log | MET | 140/140 |
| B1 | A quota keeps B alive when A takes all SRAM | MET | M0-M1: B fails >= 95 %; M2-M6: B never fails |
| B2 | Only the reserve keeps B alive when SYSTEM takes all SRAM | MET | M0-M3: B fails >= 95 %; M4-M6: B never fails |
| B3 | Control: B without allocations is not disturbed | MET | M0-M6: B never fails |
| B4 | Waiting for memory completes the image burst | MET | M0-M2: < 50 % of the frames; M3-M6: all frames |
| B5 | Waiting for memory survives a slow receiver | MET | M0-M2: some frames dropped; M3-M6: all frames |
| B6 | The frame delay returns to normal after the receiver recovers | MET | M0-M6: recovers before the run ends |
| B7 | Budget inheritance bounds the priority inversion | MET | M3-M5: >= 300 ticks; M6: <= 100 ticks |
| C1 | Context switch costs at most 5 % more than M0 | CHIP ONLY | timing of an emulator is not evidence |
| C2 | A 256-byte allocate and free pair costs at most 10 us more than M0 | CHIP ONLY | timing of an emulator is not evidence |
| C3 | A queue create and delete pair costs at most 10 us more than M0 | CHIP ONLY | timing of an emulator is not evidence |
| C4 | M4 to M6 lose at most 5 % of the frame rate of M3 | CHIP ONLY | timing of an emulator is not evidence |
| C5 | B delivers at least 99 % of its samples on time in every run | CHIP ONLY | timing of an emulator is not evidence |
