# F6 FP8 Pass-in-One (D3D12)

Selective backport from [wilsjo2 v0.10.1](https://github.com/wilsjo2/OptiScaler-DLSSNR-PreSR-Multipass/tree/cb6b60770b7b08d4d3d7cb38bf72dde92653c81c), `standalone/NrCapture/nvfp4/NrFp8.cpp` and `NrFp8Sets.h`, on top of F6 `a153ecdc`. This change adds new FP8 choices alongside the existing NVFP4 choices; it does not change the default model or import the upstream proxy, launcher or ASI.

| Menu choice | Saved preset | Required files under `OptiScaler/nvfp4/fp8` beside the running DLL |
| --- | ---: | --- |
| FP8 2x Pass-in-One (4K) | 23 | `fp8_set5.txt`, `fp8_set5.bin` |
| FP8 3x Pass-in-One (4K) | 24 | `fp8_set6.txt`, `fp8_set6.bin` |

The published standard archive `OptiScaler-NR-v0.10.1.zip` advertises SHA256 `14C7ED4890FC9A139BEA5126EF82C2CE56A97DA09C870643D30626F55993045D`. The four assets are not embedded in F6 and were not installed or verified against a full download in this work. Do not replace the old NVFP4 weights or copy the upstream binaries into an F6 slot. Extract only the exact model assets from a verified standard release for an isolated runtime test.

F6 preserves the saved preset and outer pass count. Only NGX feature creation receives the Model A carrier ID. The evaluation checks the start kernel, weighted indices, ABI, successful launches and complete sequence on the current list and recording generation. Pending, missing or incompatible weights leave the game picture unchanged. The copy queue has its own fence; every model reader holds the weights on F6's existing GPU recording token. No fence wait is added to the evaluation path; first use still reads weights from disk and allocates the transfer. The menu's recorded status is not GPU completion or a visual receipt.

D3D12 execution is wired, including paths that bridge to it; native Vulkan and the D3D12 driver proxy do not run these FP8 models. The backport does not add INT8, the newer NVFP4 4K sets, legacy FP8 aliases or native Vulkan FP8. No ordinary model fallback is permitted when an FP8 choice failed. For a GPU acceptance run, use a compatible NVIDIA NR DLL on RTX 40/50 with `Passes=1`, check both IDs produce finite new pixels from their exact weight pairs, then switch back to an ordinary preset and retry with one weight pair missing. Confirm the actual submitting queue and loaded DLL; do not infer real-model behavior from the WARP mock.

Validation: Release x64 syntax checks cover the five touched translation units. `Fp8Dx12`, the two manifest suites, and the three NVFP4 regressions cover exact selection, both synthetic weight uploads on WARP, incorrect list/preset/generation, incomplete or failed launches, and ordinary-model forwarding. `NrGpuExecutionLifetime`, `NrDetailHistoryRuntime`, `NrReconfiguration`, and `NrDeferredContract` cover related retirement and cached-output paths. Native CUDA output, real-game acceptance, and GPU performance are not yet measured.
