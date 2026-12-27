Target: board. Commit 2f65cc489e16. 70/70 runs done, 0 failed.

| Id | Criterion | Verdict | Detail |
|---|---|---|---|
| B0 | Every planned run ends with a valid log | MET | 70/70 |
| B1 | A quota keeps B alive when A takes all SRAM | MET | M0-M1: B fails >= 95 %; M2-M6: B never fails |
| B2 | Only the reserve keeps B alive when SYSTEM takes all SRAM | MET | M0-M3: B fails >= 95 %; M4-M6: B never fails |
| B3 | Control: B without allocations is not disturbed | MET | M0-M6: B never fails |
| B4 | Waiting for memory completes the image burst | NOT MET | ext M3: frames_done_pct = 98.9583, expected all frames |
| B5 | Waiting for memory survives a slow receiver | MET | M0-M2: some frames dropped; M3-M6: all frames |
| B6 | The frame delay returns to normal after the receiver recovers | MET | M0-M6: recovers before the run ends |
| B7 | Budget inheritance bounds the priority inversion | MET | M3-M5: >= 300 ticks; M6: <= 100 ticks |
| C1 | Context switch costs at most 5 % more than M0 | MET | M1 -2.0 (bound -2.0, limit 33.8); M2 -2.0 (bound -2.0, limit 33.8); M3 -2.0 (bound -2.0, limit 33.8); M4 -2.0 (bound -2.0, limit 33.8); M5 -2.0 (bound -2.0, limit 33.8); M6 +0.0 (bound +0.0, limit 33.8) |
| C2 | A 256-byte allocate and free pair costs at most 10 us more than M0 | MET | M1 +1206.0 (bound +1206.0, limit 2400.0); M2 +1206.0 (bound +1206.0, limit 2400.0); M3 +1227.0 (bound +1227.0, limit 2400.0); M4 +1251.0 (bound +1251.0, limit 2400.0); M5 +1256.0 (bound +1256.0, limit 2400.0); M6 +1256.0 (bound +1256.0, limit 2400.0) |
| C3 | A queue create and delete pair costs at most 10 us more than M0 | MET | M1 +1240.0 (bound +1240.0, limit 2400.0); M2 +1240.0 (bound +1240.0, limit 2400.0); M3 +1262.0 (bound +1262.0, limit 2400.0); M4 +1286.0 (bound +1286.0, limit 2400.0); M5 +1291.0 (bound +1291.0, limit 2400.0); M6 +1291.0 (bound +1291.0, limit 2400.0) |
| C4 | M4 to M6 lose at most 5 % of the frame rate of M3 | MET | M4 -0.0 (bound -0.0, limit 0.4); M5 -0.0 (bound -0.0, limit 0.4); M6 -0.0 (bound -0.0, limit 0.4) |
| C5 | B delivers at least 99 % of its samples on time in every run | MET | M3-M6: >= 99 % |
