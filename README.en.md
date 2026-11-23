# DLSS5 F6 NEXT

[简体中文](README.md)

An experimental image enhancement project based on OptiScaler, primarily for Genshin Impact, Honkai: Star Rail, and Zenless Zone Zero. It provides configuration and debugging tools for super resolution (SR), neural rendering (NR), frame generation (FG), and NR detail retention.

The project is still under development, with image quality, compatibility, and latency still needing improvement. Read the [known issues](#known-issues) before use, and adjust settings for each game and GPU.

## Features

| Feature | Purpose |
|---|---|
| SR: Super resolution | Reconstructs a lower-resolution rendered image at the output resolution |
| NR: Neural rendering | Applies neural rendering, with controls for the model, strength, and other settings |
| NR detail retention | Retains details produced by NR across frames, with controls for history duration, strength, and debug previews |
| FG: Frame generation | Integrates frame generation, with separate settings for the input source, output method, and requested generated frames |
| Debugging interface | Shows input resources, NR history contributions, runtime status, and timing information; timing currently has known issues |

SR, NR, and FG are configured separately. Enabling one does not mean the others are active. The requested number of generated frames does not establish the actual displayed frame rate.

Experimental MI shares one package picker across Genshin GIMI, Star Rail SRMI, and Zenless Zone Zero ZZMI, with separate saved state per game. The existing DX11 loader remains available. ZZZ's [native DX12 loader](docs/F6-ZZMI-DX12.md) supports key-driven part selection, conditional indexed draws, native index-buffer identity capture, and DDS materials on verified pixel-shader slots. Three Phoenix Body D geometry variants match their offscreen references. DX11 character hashes, SlotFix mappings, and game skinning do not carry over automatically; the complete outfit has not been verified in game.

Star Rail SRMI loads Rocket's unmodified Robin Summeretto package in an offscreen host and renders representative hair, face, and body subdraws. Separate offscreen cases cover native compute skinning, transparency masks, and the outfit UI. Full in-game acceptance is pending. See the [test record](docs/F6-SRMI-ROCKET.md).

Under Pro → MI → Texture packs (streaming), add the INI files for standalone texture packs. Higher entries win ties; explicit bindings in outfit mods take precedence. A DX11 game source draws the original while a PNG or DDS is loading. Re-enter the area or restart to capture textures created before enablement. The feature is off by default and does not replace the Genshin FSR bridge. See the [streaming and validation guide](docs/F6-MI-TEXTURE-STREAM.md) for incremental pack import and optional DirectStorage.

MI input follows each package's declarations and shares the window focus and menu input rules. A cycle advances once per press. Keyboard and mouse `hold` bindings restore their variables on release or focus loss. Complete Core and package compatibility still requires verification for each game.

The upper-left monitor shows the source API rate and the output FPS reported by the SDK, including FG. It shows unknown when reliable counts are unavailable. FG status distinguishes waiting for input, input gaps, enabled with output unconfirmed, and observed SDK output. Check these observations against the game picture.

The experimental [TAA input](docs/F6-TAA-INPUT.md) analyzes D3D11 TAA/TAAU color, native motion, depth, and jitter for the existing SR backends. It is off by default. Select automatic replacement and automatic candidate selection on the SR page; no profile is required. A `*` means candidate inputs passed checks; replacement also requires a valid output from the current frame. Star Rail and Zenless Zone Zero have camera and motion contracts. SR first uses the current TAA target, then reconstructs at the actual final extent after a complete enlargement chain is verified. The latest revision captures post-processing resources from shaders with stripped reflection data and retains the NGX feature while a skill temporarily disables TAA. Valid current inputs reset history on return. Unknown constants, stale frames, ambiguous cameras, and unverified chains preserve the original picture. Actual DLL host tests passed on both DX11 backends; in-game TAA, clarity at 0.6 render scale, skill recovery, NR depth/motion, and performance still require game validation.

**6× frame generation on RTX 40 series GPUs is provided by ASI. This project contains no code for that functionality and does not distribute ASI.**

In Star Rail, automatic TAA replacement disables the Keep FG resident and Keep NR resident controls and explains why they are unavailable. Their existing availability rules apply again when returning to a supported input mode; saved residency settings are preserved.

## Before you start

- Windows x64, with a GPU, drivers, and runtime libraries compatible with your chosen features.
- A way to load OptiScaler into the game, with its complete runtime directory.
- Compatible runtime libraries for each NVIDIA SR, NR, or FG feature you use. NR currently targets NVIDIA RTX; support for specific models depends on the supplied model and runtime. AMD NR, Intel NR, and automatic GPU configuration remain on the roadmap.
- If you use an external FSR bridge, prepare the bridge and game settings according to its documentation. Integration methods are not interchangeable between games.

Back up your existing configuration before installing. Keep separate settings and runtime library selections for Genshin Impact, Honkai: Star Rail, and Zenless Zone Zero.

## Setup and usage

### 1. Prepare the runtime directory

Use this project's DLL in an existing OptiScaler runtime package that is compatible with the target game. Keep the libraries, configuration files, and supporting subdirectories required by that package. Copying only the main DLL does not provide all dependencies for SR, NR, and FG.

| Component | Required supporting files |
|---|---|
| NR | Matching `nvngx_dlssnr.dll` and `nvngx.dll_dlssnr.dll` |
| Streamline FG | A complete, version-matched `streamline/` directory under the dependency root, including `sl.*` and `nvngx_dlssg.dll` |
| Configuration and other dependencies | Each game's configuration, the original package's other runtime libraries, and licenses; `[Libraries] OptiDllPath` must point to the actual dependency root |

If your launcher supports custom OptiScaler packages, import the runtime directory using the launcher's procedure and select it for the target game. When using a loader directly, follow that loader's directory and DLL naming rules.

- **Genshin Impact:** Integration currently requires an [external FSR-to-DLSS/NGX bridge](https://github.com/AizawaHikaru233/genshin_fsr_brigde). Select FSR anti-aliasing in the game and follow the bridge's instructions. Adding this project's DLL alone does not connect Genshin Impact's inputs.
- **Honkai: Star Rail and Zenless Zone Zero:** Use an integration method and separate configuration compatible with each game, including the required in-game DLSS option or external bridge. Opening the menu or enabling in-game DLSS alone does not prove that SR, NR, or FG inputs are connected.

Restart the game after changing configuration files or runtime libraries.

NVFP4 models require an **RTX 50 series GPU and D3D12 processing**. Select `Original - NVFP4`, `NVFP4 2xPass-in-one`, or `NVFP4 3xPass-in-one` under Model Preset and keep the supplied weights in `OptiScaler/nvfp4/` beside the main DLL. `tools/runtime/Install-F6Nvfp4Assets.ps1 -DestinationDirectory <asset-folder>` downloads and verifies the pinned upstream model package. The NR runtime must still offer preset A. Each fused 2x/3x model runs once per F6 layer and preserves the configured layer count. These models are separate from the existing experimental hybrid precision option. Missing assets, unsupported hardware, or native Vulkan processing reject the requested model output.

### 2. Open the interface and enable features one at a time

Open the interface using the menu hotkey in your active configuration. The source default is **Insert**; runtime packages or personal presets may change this key.

Use **CN / EN** at the bottom of the menu to switch languages. Click **Save Settings** to save your choice.

Look value fields accept finite values below or above the slider's drag range. After saving, the exact value is retained through reload and GPU upload instead of being clipped back to the drag range. Skin structure, skin detail/light, and skin colour controls use the range **-1 to 20**.

**Pass count is not a colour or strength multiplier.** Each pass has its own model intensity. Final composition applies detail and colour strength once; Replace bypasses both. Edit the final Look on the NR Global page, or enable independent Look and edit each active layer instead. The two profiles remain saved and the final pass does not repeat a layer Look.

The Look **Highlights** slider scales the edit NR makes to bright parts of the source. In the final view, compare `0` and `2` on a bright surface where toggling NR already changes the picture. A surface the model leaves alone looks the same at both settings. **Brightening ceiling** limits the positive exposure change, with `0` meaning unlimited.

The model's skin structure control requires Auto Skin Mask on the same pass. Editing skin structure also enables that pass's mask. Saving, changing pages, and closing the menu commit pending numeric edits; opening a page preserves existing values. Check the image to confirm that the model detects the character's skin.

Under **Neural Rendering → NR Global → Colour → Skin and environment (final edit)**, enable **Separate skin / environment controls**, then **Faithful anime skin tones**. It keeps more of the source skin colour and softens strong brightening or darkening in that region. Check **Preview colour mask**: warm materials may also be selected, while eye whites usually are not. The option is off by default and can be saved with **Save Settings**.

1. Confirm that SR receives the game's image, then adjust the upscaling method and image quality.
2. Enable NR on its own. Once you have confirmed the effect, adjust its model and strength.
3. Enable NR detail retention if needed. Check moving objects, changes in occlusion, and backgrounds for ghosting.
4. Enable FG last. Confirm its input source and output method, then check smoothness and latency.

Change one group of settings at a time so you can identify which feature produces each effect. NR models and detail retention add processing cost; the actual cost depends on your GPU, resolution, and settings.

For effects before super resolution, leave HoYoShade and OpenHoYoShade injection off in the launcher. In the game, open `Insert → Pro → HoYoShade filters` and select “Before super resolution.” In Genshin, “Enable iMMERSE MXAO” also enables Launchpad and selects the applicable RGBA8 source value mode. Toggle and reorder individual techniques or select a technique to edit its parameters. The CN menu translates the six included iMMERSE effects; other effects keep their authored text. “Save effect preset” keeps the settings for the next launch in `%LOCALAPPDATA%\OptiScaler\HoYoShade\<game executable name>\BeforeSR.ini`. The editor supports DX11 and DX11-on-DX12; the F6-managed runtime does not open the ReShade overlay on `Home`.

Star Rail and ZZZ TAA inputs do not need an FSR bridge. Offscreen R11, FP16, and FP32 pixel tests pass on both DX11 routes. Native DX11 effects before super resolution currently require the F6-managed core. Other games, effects, and combinations with NR or FG need their own validation. An external bridge configured with `external` also requires the user to enable OptiScaler for that game in the launcher.

### 3. Use your own ASI plugins

Get the release package from [dashdogy/MFG-Unlocker Releases](https://github.com/dashdogy/MFG-Unlocker/releases). See the [upstream OptiScaler guide](https://github.com/dashdogy/MFG-Unlocker/blob/main/docs/optiscaler.md#menus) for integration and menu instructions.

Extract the package, rename `MFGUnlocker.dll` to `MFGUnlocker.asi` (change only the file extension), and place it in your own separate plugin directory. Configure the `OptiScaler.ini` actually used by that game:

```ini
[Plugins]
Path = <absolute path to your plugin directory>
LoadAsiPlugins = true
```

Replace the placeholder with a real path, then restart the game. The project provides a general plugin loader and does not download, package, or copy ASI. Plugin initialization, SDK support for the requested features, and the final image must each be checked separately.

When using this project's frame generation pipeline, set `[FrameGen] External = false`. ASI plugin loading is a separate setting.

## Configurations for the three games

These configuration snapshots were exported on **2026-11-13** from each game's current runtime directory. They preserve the separate SR, NR, detail retention, FG, and interface settings for reference and adjustment.

| Game | Configuration | NR `WorkingScale` | Companion NR library |
|---|---|---|---|
| Genshin Impact | [OptiScaler.ini](configs/genshin/OptiScaler.ini) | `0.84` | Custom version; supply your own |
| Honkai: Star Rail | [OptiScaler.ini](configs/star-rail/OptiScaler.ini) | `0.86` | `310.9.16-SF` |
| Zenless Zone Zero | [OptiScaler.ini](configs/zenless-zone-zero/OptiScaler.ini) | `0.81` | `310.9.16-SF` |

All three retain `FGInput=Upscaler`, `FGOutput=DLSSG`, `External=false`, `LoadAsiPlugins=true`, and a request for 5 generated frames (a target total multiplier of 6×). Actual support and the displayed multiplier depend on the GPU, runtime libraries, and your own ASI.

1. Back up the target game's existing configuration, then save the corresponding file as the `OptiScaler.ini` actually loaded by that game. With a launcher, apply it through the launcher's configuration import or persistence mechanism so an old preset does not overwrite it at startup.
2. Replace `[Libraries] OptiDllPath = <DEPENDENCY_ROOT>` with the absolute path to your dependency root directory, not a DLL file, and `[Plugins] Path = <USER_PLUGIN_DIRECTORY>` with the absolute path to your plugin directory. Replace each entire placeholder, including the angle brackets, before use.
3. Prepare the required runtime libraries and plugins, then manually restart the game. If you do not use ASI, adjust plugin loading and the FG request accordingly.

The public copies remove machine-specific paths, reset the log filename to `auto`, and omit legacy frame generation settings that the current F6 no longer reads. They are snapshots of the current settings, subject to the known issues below, and are not universal recommendations or evidence of successful testing in the games. The INI files do not include DLLs, models, or ASI.

## Known issues

The following issues were confirmed by the user and remain unresolved as of **2026-11-17**:

- Frame generation produces ghosting.
- NR detail retention produces ghosting.
- Automatic HDR mode can produce color blocks. A color-range correction is implemented but still needs in-game visual validation.
- TAA input remains experimental. Star Rail image clarity at a 0.6 render scale, and ZZZ TAA detection and open-world stability, still need in-game validation.
- Genshin NR can produce severe noise and flicker, including whitening while rotating the camera. Temporal denoising and input-phase corrections are implemented but still need in-game visual validation; existing final-history stabilisation settings are not reduced automatically.
- HUDless does not work.
- Frame generation causes slight GPU queue buildup.
- NR details can persist on objects at different depths, with poor results on backgrounds.
- Super resolution takes too much processing time.
- NR detail retention has high processing cost and latency.
- SDK output FPS including FG and unified FG status are implemented, but still require validation in each game; routes without reliable counts show unknown.
- Reflex timing incorrectly attributes simulation and queueing time to the first timing item.

The interface's timing information alone cannot establish the full cost of FG, the actual displayed frame rate, or latency at each stage.

## Roadmap

- [ ] MI integration and compatibility for Genshin GIMI, Star Rail SRMI, and Zenless Zone Zero ZZMI.
- [ ] Run ReShade before super resolution: Launchpad and MXAO are verified before DLSS in Genshin’s open world; other games still need validation.
- [ ] XeFG integration and validation.
- [ ] AMD NR.
- [ ] Intel NR.
- [ ] Automatic configuration for different GPUs.
- [ ] UI redesign.

These items remain unfinished. Existing code or options in the repository do not mean that the complete feature is available.

## Build from source

The product source is on the `codex/f6-rewrite` branch. Install the Visual Studio 2022 C++ build tools, MSVC v143, and the Windows SDK, then run the following in its Developer PowerShell:

```powershell
git clone --branch codex/f6-rewrite https://github.com/thx114/DLSS5-F6-NEXT.git
cd DLSS5-F6-NEXT
$repoRoot = (Get-Location).Path
$null = [IO.Directory]::CreateDirectory("$repoRoot/build")
$compilerWorkers = [Math]::Min(8, [Environment]::ProcessorCount)
$savedCompilerFlags = $env:_CL_
try {
  $env:_CL_ = "/MP$compilerWorkers /FS"
  MSBuild .\OptiScaler\OptiScaler.vcxproj /t:Build /m:1 `
    /p:Configuration=Release /p:Platform=x64 `
    "/p:SolutionDir=$repoRoot/" "/p:IntDir=$repoRoot/build/obj/" `
    "/p:OutDir=$repoRoot/build/out/" /p:PostBuildEventUseInBuild=false `
    /fileLogger "/fileLoggerParameters:LogFile=$repoRoot/build/msbuild.log;Verbosity=normal;Encoding=UTF-8"
  if ($LASTEXITCODE -ne 0) { throw "MSBuild failed: $LASTEXITCODE" }
} finally {
  $env:_CL_ = $savedCompilerFlags
}
```

Keep `OptiScaler/` and `external/` in the same parent directory. The example uses up to 8 compiler workers. The output is `build/out/OptiScaler.dll`, with a UTF-8 build log at `build/msbuild.log`. Prepare the runtime libraries and game integration as described above.

## Report an issue

Include the game and its version, GPU and driver, project build, graphics API, resolution, and the settings for SR, NR, detail retention, and FG. Describe reproduction steps where possible, and provide the relevant logs or images. Distinguish ghosting, frame drops, latency, and incorrect timing displays.

For input previews and NR history debugging, see the [diagnostics guide on the product branch](https://github.com/thx114/DLSS5-F6-NEXT/blob/codex/f6-rewrite/docs/F6-GUIDE-DIAGNOSTICS.md) (Chinese). Development collaboration rules are in [AGENTS.md](AGENTS.md) (Chinese).

## License

See [LICENSE](LICENSE) for the project license, and [Licenses](Licenses/) and the dependency directories for third-party notices.

### NR reconstruction (experimental)

Enable **NR reconstruction (experimental)** in **Neural Rendering → Multi-frame NR reuse**, with NR enabled first. It is off by default. Start with strength **0.85**, spatial denoising **0.45**, history **100 ms**, and change response **0.75**. Shorten history or increase response for trails; lower spatial denoising for softer detail.

On the DX12 resolved-scene path, reconstruction stabilizes the **brightness gain from NR relative to the source** at half the working width and height. The full-size composite uses current-frame colour and alpha. It checks previous visibility against depth, motion and source brightness per output pixel; rejected pixels keep the fresh NR result. The green diagnostic shows low-frequency history weight before that final visibility test. The model-grid path still reconstructs detail and illumination separately.

The reconstruction **depth threshold** (up to `0.40`) lets grass layers with corroborating surface evidence share brightness without disabling disocclusion checks. The **motion threshold** (`0.05–64.00` output pixels) applies to the residual after locally supported camera motion is removed. Without that evidence, a stricter limit remains. Current motion still drives reprojection; the threshold neither limits camera speed nor disables current-frame NR. Purple denotes a local motion mismatch, light grey invalid motion, and brown a full-resolution visibility veto.

The `[DlssNr]` settings `ReconstructionDepthTolerance` and `ReconstructionMotionTolerance` inherit the previous values when absent. Ordinary detail reuse, the shared colour threshold, and Look settings are unchanged.

While reconstruction is on, the page shows strength, history, and the three thresholds. Spatial denoising, change response, and the legacy blend are under **Advanced reconstruction**. Turning reconstruction off restores the regular reuse controls. In the debug window, **Measure history contribution (GPU readback)** is off by default; you can still select a diagnostic image independently.

The mode runs the full NR model on each source frame and reconstructs its signed edits using current depth, motion, scene colour and short history. It owns detail history while enabled and preserves existing reuse settings. Supported on existing DX12 NR paths, including DX11→DX12; Vulkan is currently unsupported. It does not integrate NVIDIA Ray Reconstruction. Controlled pixel tests cover noise, stable detail and transitions; game visuals and GPU cost still require manual validation.
