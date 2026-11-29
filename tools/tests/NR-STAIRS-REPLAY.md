# NR floor and stairs replay

```powershell
pwsh -NoProfile -File tools/tests/Test-NrStairsReplay.ps1
pwsh -NoProfile -File tools/tests/Test-NrStairsReplay.ps1 `
    -CandidateSourceRoot OptiScaler -CandidateCso build/nr-rejection-shaders/nr_genshin_endpoint.cso
```

The replay needs MSVC, Python 3.8+ and D3D12 WARP. It reads `build/zzz-reshade-58084` without modifying it. It checks the complete `10359A561706…` DLL SHA256 and proves the frozen Genshin endpoint DXIL is both in that DLL and byte-identical to the frozen CSO. It dispatches the existing production `PresentFb16::Pass` through the WARP test fixture, with RGBA16F SDR inputs and default rejection tuning. For the candidate, both runs use the same executable; A clears `SceneColourContract` bit 8, B sets it. Each run starts with separate history, and candidate A must reproduce the entire frozen fused stream byte-for-byte before B is scored. Supplying `-CandidateCso` also binds the candidate header to that exact DXIL container.

Ten 28-frame sequences cover still and fractional two-axis/reversing camera motion, staggered stone tiling, four treads and risers plus a slanted ramp, low-contrast texture, a high-frequency edit with unequal neighbours, changing Raw detail, brightening and darkening, and a moving/appearing/disappearing foreground. Geometry and visibility labels do not depend on an NR output or its rejection reasons. `actor_cover` is a current actor pixel with prior background in its history footprint; `actor_reveal` is the reverse; `actor_contour` is current mixed coverage. `outside` means the history center is beyond even the nearest valid texel, while `border` is the fractional fringe. `invalid_guide` is an in-frame invalid guide region. No-model and no-dispatch frames have no fused entry; there is no synthetic model-output entry for the no-model frame. Seeds after those gaps and at a scripted cut require exact fresh pass-through; fresh alpha, hard out-of-window and invalid-guide samples are also exact controls. This tests the endpoint under those inputs, not the game's ability to detect a cut or choose the route.

Outputs are under `build/nr-stairs-62212/replay-*`:

- `identity.json` in each variant, `test-sources.json`, `score.json`: source/shader hashes, byte-equal input streams and candidate A check.
- `cohorts.csv`: Raw, fresh, and fused error against the same known clean edit in linear luma. Temporal RMS compares current error with its bilinearly reprojected prior error only where the independent surface-ownership labels allow it. Alias-neighbour gradient error measures adjacent-pixel differences in that error, not mere smoothness. `phase` denotes camera motion, not actor motion.
- `paired.csv`, `stair_edges.csv`, `counterexamples.csv`: paired pixel changes; independent stair-edge cohort split by the default `.065` Raw cross sub-threshold; worst added error per cohort with frame and zero-based pixel coordinates.
- `schedule.csv` and per-run `frames.csv`: actual replay dispatches, missing outputs and reset kinds; `warp-process-wall-ms.json` is diagnostic process wall time including setup, transfers, and readback, not GPU timing.

The guide uses fixture motion/validity and fresh uses a deterministic simulated model edit. This is falsification evidence for the endpoint, not footage replay, captured optical flow, model diagnosis, HDR, full-resolution visual acceptance, or game GPU performance.
