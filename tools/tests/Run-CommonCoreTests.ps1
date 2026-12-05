#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat',
    [string]$Python = 'D:/APPS/conda/python.exe',
    [string[]]$SuiteName = @(),
    [ValidateSet('All', 'Changed', 'Core', 'FG', 'MI', 'Menu', 'NR', 'Interop', 'Runtime', 'TAA', 'ZZMI')]
    [string[]]$Scope = @('All'),
    [switch]$Fast,
    [int]$MaxParallel = 8,
    [switch]$SkipSharedRegression
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if ($MaxParallel -lt 1) { $MaxParallel = 1 }
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output = Join-Path $root 'build/common-core-tests'
$null = [IO.Directory]::CreateDirectory($output)
$sdk = Join-Path $root 'external/nvngx_dlss_sdk'
$streamline = Join-Path $root 'external/streamline'
$include = Join-Path $root 'OptiScaler/include'
$simpleini = Join-Path $root 'external/simpleini'
$env:VSLANG = '1033'

# Import MSVC x64 build environment once per run instead of spawning VsDevCmd.bat per suite.
if (!(Get-Command cl.exe -ErrorAction SilentlyContinue) -or !$env:INCLUDE -or !$env:LIB) {
    $vsEnvLines = & cmd.exe /d /s /c ('call "{0}" -no_logo -arch=x64 -host_arch=x64 >nul && set' -f $DevCmd)
    if ($LASTEXITCODE -ne 0) { throw "Failed to initialize VS build environment from $DevCmd" }
    foreach ($line in $vsEnvLines) {
        $eq = $line.IndexOf('=')
        if ($eq -gt 0) {
            $k = $line.Substring(0, $eq)
            $v = $line.Substring($eq + 1)
            [Environment]::SetEnvironmentVariable($k, $v, 'Process')
        }
    }
}
$suites = @(
    @{ Name = 'ZzmiDx12MeshWarp'; Source = 'OptiScaler/mods/zzmi/tests/mesh_warp.cpp'; AdditionalSource = @('OptiScaler/mods/zzmi/tests/pipeline_slots.cpp','OptiScaler/mods/zzmi/ZzmiDx12.cpp','OptiScaler/mods/zzmi/ZzmiMesh.cpp','OptiScaler/mods/zzmi/ZzmiOverlay.cpp','OptiScaler/mods/zzmi/ZzmiMaterial.cpp','OptiScaler/mods/zzmi/ZzmiVertexContract.cpp','OptiScaler/mods/gimi/GimiDds.cpp','OptiScaler/mods/gimi/GimiPlan.cpp','OptiScaler/mods/gimi/GimiConfig.cpp','OptiScaler/mods/gimi/GimiHostConfig.cpp','OptiScaler/mods/gimi/GimiIdentity.cpp','OptiScaler/mods/gimi/GimiFormats.cpp','OptiScaler/mods/gimi/GimiCommands.cpp','OptiScaler/mods/gimi/GimiUserState.cpp'); CompilerFlags = '/fp:precise /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING'; Libraries = ('user32.lib d3d12.lib dxgi.lib d3dcompiler.lib "{0}"' -f (Join-Path $root 'OptiScaler/library/detours/detours.lib')) },
    @{ Name = 'MiKeyInput'; Source = 'OptiScaler/mods/gimi/tests/key_input.cpp'; AdditionalSource = @('OptiScaler/mods/gimi/GimiConfig.cpp', 'OptiScaler/mods/gimi/GimiHostConfig.cpp', 'OptiScaler/mods/gimi/GimiPlan.cpp', 'OptiScaler/mods/gimi/GimiCommands.cpp'); Optimization = '/O2'; CompilerFlags = '/fp:precise /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING'; CheckNoWindowsHeaders = $true },
    @{ Name = 'MiModPicker'; Source = 'OptiScaler/menu/tests/MiModPickerTests.cpp'; CompilerFlags = '/DNOMINMAX /DWIN32_LEAN_AND_MEAN' },
    @{ Name = 'Fp8ManifestParse'; Source = 'OptiScaler/dlssnr/tests/NrFp8WeightManifestParseTests.cpp' },
    @{ Name = 'Fp8ManifestNoFallback'; Source = 'OptiScaler/dlssnr/tests/NrFp8WeightManifestNoFallbackTests.cpp' },
    @{ Name = 'Fp8Dx12'; Source = 'OptiScaler/dlssnr/tests/NrFp8Dx12Tests.cpp'; AdditionalSource = 'OptiScaler/dlssnr/NrFp8Dx12.cpp'; StubInclude = 'external/nvapi'; CompilerFlags = '/DOPTI_FP8_DX12_TEST'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'Nvfp4Selection'; Source = 'OptiScaler/dlssnr/tests/nvfp4/fixture.cpp'; AdditionalSource = 'OptiScaler/dlssnr/NrNvfp4.cpp'; StubInclude = 'OptiScaler/dlssnr/tests/nvfp4/stubs' },
    @{ Name = 'Nvfp4UploadLifetime'; Source = 'OptiScaler/dlssnr/tests/nvfp4/UploadLifetimeTests.cpp'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'Nvfp4DispatchAdmission'; Source = 'OptiScaler/dlssnr/tests/nvfp4/DispatchAdmissionTests.cpp'; StubInclude = 'OptiScaler/dlssnr/tests/nvfp4/stubs' },
    @{ Name = 'FrameOutputRate'; Source = 'OptiScaler/framegen/tests/FrameOutputRateTests.cpp' },
    @{ Name = 'FgRuntimeStatus'; Source = 'OptiScaler/framegen/tests/FgRuntimeStatusTests.cpp' },
    @{ Name = 'GimiLanguage'; Source = 'OptiScaler/mods/gimi/tests/command_semantics.cpp'; AdditionalSource = @('OptiScaler/mods/gimi/GimiConfig.cpp', 'OptiScaler/mods/gimi/GimiHostConfig.cpp', 'OptiScaler/mods/gimi/GimiPlan.cpp', 'OptiScaler/mods/gimi/GimiCommands.cpp'); Optimization = '/O2'; CompilerFlags = '/fp:precise /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING'; CheckNoWindowsHeaders = $true },
    @{ Name = 'GimiDiffusePrefilter'; Source = 'OptiScaler/mods/gimi/tests/diffuse_prefilter.cpp'; Optimization = '/O2' },
    @{ Name = 'GimiDx11Plan'; Source = 'OptiScaler/mods/gimi/tests/dx11_plan.cpp'; AdditionalSource = @('OptiScaler/mods/gimi/GimiConfig.cpp', 'OptiScaler/mods/gimi/GimiHostConfig.cpp', 'OptiScaler/mods/gimi/GimiPlan.cpp', 'OptiScaler/mods/gimi/GimiDrawCache.cpp', 'OptiScaler/mods/gimi/GimiFormats.cpp', 'OptiScaler/mods/gimi/GimiIdentity.cpp'); CompilerFlags = '/DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING' },
    @{ Name = 'MiTextBlend'; Source = 'OptiScaler/mods/gimi/tests/text_blend.cpp'; AdditionalSource = @('OptiScaler/mods/gimi/GimiConfig.cpp', 'OptiScaler/mods/gimi/GimiHostConfig.cpp', 'OptiScaler/mods/gimi/GimiPlan.cpp', 'OptiScaler/mods/gimi/GimiTextRender.cpp'); CompilerFlags = '/DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING'; Libraries = 'd3d11.lib dxgi.lib d3dcompiler.lib user32.lib' },
    @{ Name = 'MiUserState'; Source = 'OptiScaler/mods/gimi/tests/user_state.cpp'; AdditionalSource = @('OptiScaler/mods/gimi/GimiConfig.cpp', 'OptiScaler/mods/gimi/GimiHostConfig.cpp', 'OptiScaler/mods/gimi/GimiPlan.cpp', 'OptiScaler/mods/gimi/GimiCommands.cpp', 'OptiScaler/mods/gimi/GimiUserState.cpp'); Optimization = '/O2'; CompilerFlags = '/fp:precise /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING'; Libraries = 'Shell32.lib Ole32.lib Uuid.lib' },
    @{ Name = 'Dx11StateGuardWarp'; Source = 'OptiScaler/upscalers/tests/upstream-absorption/StateGuardWarpTests.cpp'; Libraries = 'd3d11.lib d3dcompiler.lib' },
    @{ Name = 'DepthFinderLifecycle'; Source = 'OptiScaler/runtime/tests/DepthFinderLifecycleTests.cpp'; AdditionalSource = 'OptiScaler/native/DepthFinderCore.cpp' },
    @{ Name = 'Dx11ShaderOwnership'; Source = 'OptiScaler/upscalers/tests/upstream-absorption/ShaderOwnershipTests.cpp'; StubInclude = 'build/common-core-tests'; Libraries = 'd3d11.lib' },
    @{ Name = 'UeLowLatencyTick'; Source = 'OptiScaler/low_latency/tests/UeLowLatencyTickTests.cpp'; StubInclude = 'build/common-core-tests' },
    @{ Name = 'DescriptorHeapRangesWarp'; Source = 'OptiScaler/resource_tracking/tests/DescriptorHeapRangesWarpTests.cpp'; StubInclude = 'build/common-core-tests'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'PresentQueue'; Source = 'OptiScaler/menu/tests/PresentQueueTests.cpp'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'DlssgGameInterface'; Source = 'OptiScaler/framegen/dlssg/tests/DlssgGameInterfaceTests.cpp' },
    @{ Name = 'DlssgStartup'; Source = 'OptiScaler/framegen/dlssg/tests/StreamlineStartupTests.cpp' },
    @{ Name = 'FactoryHookTarget'; Source = 'OptiScaler/hooks/tests/FactoryHookTargetTests.cpp'; Libraries = 'dxgi.lib' },
    @{ Name = 'TaaSourceOutput'; Source = 'OptiScaler/inputs/taa/tests/TaaSourceOutputTests.cpp' },
    @{ Name = 'TaaFrameTiming'; Source = 'OptiScaler/inputs/taa/tests/TaaFrameTimingTests.cpp' },
    @{ Name = 'TaaAutomaticWarp'; Source = 'OptiScaler/inputs/taa/tests/TaaAutomaticWarpTests.cpp'; Libraries = 'd3d11.lib d3dcompiler.lib' },
    @{ Name = 'TaaProjectionJitter'; Source = 'OptiScaler/inputs/taa/tests/TaaProjectionJitterTests.cpp'; Libraries = 'd3d11.lib d3dcompiler.lib' },
    @{ Name = 'TaaShaderAnalysis'; Source = 'OptiScaler/inputs/taa/tests/TaaShaderAnalysisTests.cpp'; Libraries = 'd3dcompiler.lib' },
    @{ Name = 'TaaConsumerWarp'; Source = 'OptiScaler/inputs/taa/tests/TaaConsumerWarpTests.cpp'; Libraries = 'd3d11.lib d3dcompiler.lib' },
    @{ Name = 'TaaPassWarp'; Source = 'OptiScaler/inputs/taa/tests/TaaPassWarpTests.cpp'; Libraries = 'd3d11.lib d3dcompiler.lib' },
    @{ Name = 'FgHandoffWarp'; Source = 'OptiScaler/with_dx12/tests/fg-handoff/fixture.cpp'; StubInclude = 'build/common-core-tests'; Libraries = 'd3d11.lib d3d12.lib dxgi.lib' },
    @{ Name = 'FgScAllocatorWarp'; Source = 'OptiScaler/framegen/dlssg/tests/ScAllocatorWarpTests.cpp'; StubInclude = 'build/common-core-tests'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'BridgeRetirementWarp'; Source = 'OptiScaler/upscalers/tests/bridge-retirement/fixture.cpp'; StubInclude = 'build/common-core-tests'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'Dx11ContextRebindWarp'; Source = 'OptiScaler/with_dx12/tests/context-rebind/fixture.cpp'; StubInclude = 'build/common-core-tests'; AdditionalSource = 'OptiScaler/runtime/HookCpuTiming.cpp'; Libraries = 'd3d11.lib d3d12.lib dxgi.lib' },
    @{ Name = 'ReflexQueueTiming'; Source = 'OptiScaler/runtime/tests/ReflexQueueTimingTests.cpp' },
    @{ Name = 'BeforeSrInput'; Source = 'OptiScaler/inputs/tests/BeforeSrInputTests.cpp'; Libraries = 'd3d11.lib' },
    @{ Name = 'ReflexReportPolicy'; Source = 'OptiScaler/runtime/tests/ReflexReportPolicyTests.cpp'; StubInclude = 'external/nvapi' },
    @{ Name = 'ReflexForwarding'; Source = 'OptiScaler/hooks/tests/ReflexForwardingTests.cpp' },
    @{ Name = 'FrameLimitTimer'; Source = 'OptiScaler/runtime/tests/FrameLimitTimerTests.cpp' },
    @{ Name = 'LowLatencyOutput'; Source = 'OptiScaler/menu/tests/LowLatencyOutputTests.cpp' },
    @{ Name = 'OverlayTimingLayout'; Source = 'OptiScaler/menu/tests/OverlayTimingLayoutTests.cpp' },
    @{ Name = 'FgSourceCpuLatency'; Source = 'OptiScaler/framegen/tests/FgSourceCpuLatencyTests.cpp' },
    @{ Name = 'NrVitSplit'; Source = 'OptiScaler/dlssnr/tests/nr_vit_split.cpp' },
    @{ Name = 'NrLayerResolution'; Source = 'OptiScaler/dlssnr/tests/NrLayerResolutionTests.cpp'; StubInclude = 'external/vulkan/include' },
    @{ Name = 'DlssPresetMenu'; Source = 'OptiScaler/menu/tests/DlssPresetMenuTests.cpp' },
    @{ Name = 'NrPresentFb16Status'; Source = 'OptiScaler/menu/tests/NrPresentFb16StatusTests.cpp'; CompilerFlags = '/utf-8' },
    @{ Name = 'NrCaptureCountdown'; Source = 'OptiScaler/menu/tests/NrCaptureCountdownTests.cpp' },
    @{ Name = 'LookControls'; Source = 'OptiScaler/menu/tests/look-controls/fixture.cpp'; StubInclude = 'build/common-core-tests' },
    @{ Name = 'NrColourTransaction'; Source = 'OptiScaler/shaders/dlssnr/tests/colour-transaction/fixture.cpp'; StubInclude = 'build/common-core-tests' },
    @{ Name = 'NrColourEncoding'; Source = 'OptiScaler/shaders/dlssnr/tests/NrColourEncodingTests.cpp' },
    @{ Name = 'NrDeferredContract'; Source = 'OptiScaler/shaders/dlssnr/tests/deferred-contract/fixture.cpp'; StubInclude = 'build/common-core-tests' },
    @{ Name = 'NrPresentationOutputWarp'; Source = 'OptiScaler/runtime/tests/NrPresentationOutputWarpTests.cpp'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'NrFinishedResidualWarp'; Source = 'OptiScaler/runtime/tests/NrFinishedResidualWarpTests.cpp'; Libraries = 'd3d11.lib d3dcompiler.lib'; ShaderArgument = 'OptiScaler/shaders/dlssnr/precompile/dlssnr_finished_residual.hlsl' },
    @{ Name = 'NrFinishedResidualPolicy'; Source = 'OptiScaler/runtime/tests/ZzzFinishedResidualPolicyTests.cpp' },
    @{ Name = 'NrBridgeSourceBindings'; Source = 'OptiScaler/runtime/tests/NrBridgeSourceBindingsTests.cpp' },
    @{ Name = 'NrCompactSourceWarp'; Source = 'OptiScaler/runtime/tests/NrCompactSourceWarpTests.cpp'; Libraries = 'd3d11.lib d3dcompiler.lib'; ShaderArgument = 'OptiScaler/shaders/dlssnr/precompile/dlssnr_detail_reuse.hlsl' },
    @{ Name = 'SwapchainHookBoundary'; Source = 'OptiScaler/wrapped/tests/SwapchainHookBoundaryTests.cpp' },
    @{ Name = 'ProviderOutputLifecycle'; Source = 'OptiScaler/wrapped/tests/ProviderOutputLifecycleTests.cpp'; StubInclude = 'build/common-core-tests'; Libraries = 'd3d12.lib dxgi.lib user32.lib' },
    @{ Name = 'NrEvaluateGuides'; Source = 'OptiScaler/runtime/tests/NrEvaluateGuidesTests.cpp'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'NrDetailHistoryPolicy'; Source = 'OptiScaler/dlssnr/tests/nr_detail_history_policy.cpp' },
    @{ Name = 'NrHistoryDebug'; Source = 'OptiScaler/runtime/tests/NrHistoryDebugTests.cpp' },
    @{ Name = 'NrDetailHistoryWarp'; Source = 'OptiScaler/runtime/tests/NrDetailHistoryWarpTests.cpp'; Libraries = 'd3d11.lib d3dcompiler.lib' },
    @{ Name = 'NrReconstructV2Warp'; Source = 'OptiScaler/shaders/dlssnr/tests/NrReconstructV2GpuTests.cpp'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'NrCaptureTrigger'; Source = 'OptiScaler/dlssnr/tests/NrCaptureTriggerTests.cpp' },
    @{ Name = 'NrDetailHistoryRuntime'; Source = 'OptiScaler/shaders/dlssnr/tests/detail-history-runtime/fixture.cpp'; AdditionalSource = 'OptiScaler/shaders/dlssnr/NrGpuExecutionLifetime.cpp'; CompilerFlags = '/DDLSSNR_LIFETIME_TEST_SEAM'; StubInclude = 'OptiScaler/shaders/dlssnr/tests/detail-history-runtime/stubs'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'NrDeferredLifetime'; Source = 'OptiScaler/shaders/dlssnr/tests/deferred-lifetime/fixture.cpp'; StubInclude = 'build/common-core-tests'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'NrGpuExecutionLifetime'; Source = 'OptiScaler/runtime/tests/NrGpuExecutionLifetimeTests.cpp'; AdditionalSource = 'OptiScaler/shaders/dlssnr/NrGpuExecutionLifetime.cpp' },
    @{ Name = 'NrLayerLookWarp'; Source = 'OptiScaler/shaders/dlssnr/tests/LookWarpTests.cpp'; StubInclude = 'build/common-core-tests'; Libraries = 'd3d11.lib d3dcompiler.lib' },
    @{ Name = 'NrGpuTimeWarp'; Source = 'OptiScaler/shaders/dlssnr/tests/gpu-time/fixture.cpp'; StubInclude = 'OptiScaler/shaders/dlssnr/tests/gpu-time'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'GuideMetadata'; Source = 'OptiScaler/dlssnr/tests/GuideMetadata/GuideMetadataTests.cpp' },
    @{ Name = 'GuideObservationWarp'; Source = 'OptiScaler/dlssnr/tests/GuideMetadata/GuideObservationWarpTests.cpp'; AdditionalSource = 'OptiScaler/runtime/GuideCapture.cpp'; Libraries = 'd3d12.lib dxgi.lib d3dcompiler.lib' },
    @{ Name = 'GuideDiagnostics'; Source = 'OptiScaler/runtime/tests/GuideDiagnosticsTests.cpp' },
    @{ Name = 'GuidePairExport'; Source = 'OptiScaler/runtime/tests/GuidePairExportTests.cpp' },
    @{ Name = 'DlssgPacingLifetime'; Source = 'OptiScaler/runtime/tests/DlssgPacingLifetimeTests.cpp' },
    @{ Name = 'NrHistorySurfaceWarp'; Source = 'OptiScaler/runtime/tests/NrHistorySurfaceWarpTests.cpp'; Libraries = 'd3d11.lib d3dcompiler.lib' },
    @{ Name = 'NrWatchedLists'; Source = 'OptiScaler/runtime/tests/NrWatchedListsTests.cpp' },
    @{ Name = 'GuideSourceMetadata'; Source = 'OptiScaler/runtime/tests/GuideSourceMetadataTests.cpp' },
    @{ Name = 'GuideCalibration'; Source = 'OptiScaler/runtime/tests/GuideCalibrationTests.cpp' },
    @{ Name = 'GameHudlessWarp'; Source = 'OptiScaler/framegen/dlssg/tests/GameHudlessWarpTests.cpp'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'FgColourJoin'; Source = 'OptiScaler/framegen/dlssg/tests/FgColourJoinTests.cpp' },
    @{ Name = 'GuideCaptureWarp'; Source = 'OptiScaler/runtime/tests/GuideCaptureWarpTests.cpp'; AdditionalSource = 'OptiScaler/runtime/GuideCapture.cpp'; Libraries = 'd3d12.lib dxgi.lib d3dcompiler.lib'; StubInclude = 'build/common-core-tests' },
    @{ Name = 'GuidePreviewWarp'; Source = 'OptiScaler/runtime/tests/GuidePreviewWarpTests.cpp'; Libraries = 'd3d12.lib dxgi.lib d3dcompiler.lib'; StubInclude = 'build/common-core-tests' },
    @{ Name = 'MenuPreviewOutput'; Source = 'OptiScaler/menu/tests/PreviewOutputCacheWarpTests.cpp'; Libraries = 'd3d12.lib dxgi.lib d3dcompiler.lib'; StubInclude = 'build/common-core-tests' },
    @{ Name = 'GuideOrientation'; Source = 'OptiScaler/framegen/tests/GuideOrientationTests.cpp'; StubInclude = 'build/common-core-tests' },
    @{ Name = 'FgRetiredCopyQueue'; Source = 'OptiScaler/framegen/tests/FgRetiredCopyQueueTests.cpp' },
    @{ Name = 'ResourceFlipWarp'; Source = 'OptiScaler/shaders/resource_flip/tests/RFWarp.cpp'; Libraries = 'd3d12.lib dxgi.lib d3dcompiler.lib' },
    @{ Name = 'F6InputPolicy'; Source = 'OptiScaler/runtime/tests/F6InputPolicyTests.cpp' },
    @{ Name = 'PrivateGraphicsScope'; Source = 'OptiScaler/runtime/tests/PrivateGraphicsScopeTests.cpp'; AdditionalSource = 'OptiScaler/runtime/tests/PrivateGraphicsScopeOther.cpp' },
    @{ Name = 'HookOwnership'; Source = 'OptiScaler/runtime/tests/HookOwnershipTests.cpp'; Libraries = ('"{0}"' -f (Join-Path $root 'OptiScaler/library/detours/detours.lib')) },
    @{ Name = 'HoYoShadeEffectRequirements'; Source = 'OptiScaler/runtime/tests/HoYoShadeEffectRequirementsTests.cpp' },
    @{ Name = 'MethodHooks'; Source = 'OptiScaler/runtime/tests/MethodHooksTests.cpp'; Libraries = ('"{0}"' -f (Join-Path $root 'OptiScaler/library/detours/detours.lib')) },
    @{ Name = 'D3D11On12FactoryBoundary'; Source = 'OptiScaler/runtime/tests/D3D11On12FactoryBoundaryTests.cpp'; Libraries = ('"{0}"' -f (Join-Path $root 'OptiScaler/library/detours/detours.lib')) },
    @{ Name = 'ProviderOutputCreation'; Source = 'OptiScaler/runtime/tests/ProviderOutputCreationTests.cpp'; Libraries = ('"{0}"' -f (Join-Path $root 'OptiScaler/library/detours/detours.lib')) },
    @{ Name = 'SourcePresent'; Source = 'OptiScaler/runtime/tests/SourcePresentTests.cpp' },
    @{ Name = 'FeatureTransition'; Source = 'OptiScaler/upscalers/tests/FeatureTransitionTests.cpp' },
    @{ Name = 'Dx11BackendBinding'; Source = 'OptiScaler/upscalers/tests/backend-binding/fixture.cpp'; StubInclude = 'build/common-core-tests'; Libraries = 'd3d11.lib' },
    @{ Name = 'NgxDx12ResourceView'; Source = 'OptiScaler/upscalers/tests/NgxDx12ResourceViewTests.cpp' },
    @{ Name = 'Dx11OutputCopy'; Source = 'OptiScaler/with_dx12/tests/output-copy/fixture.cpp'; StubInclude = 'build/common-core-tests' },
    @{ Name = 'Dx11OutputCopyWarp'; Source = 'OptiScaler/with_dx12/tests/output-copy/warp.cpp'; Libraries = 'd3d11.lib' },
    @{ Name = 'InteropSwapchainPolicy'; Source = 'OptiScaler/with_dx12/tests/InteropSwapchainPolicyTests.cpp' },
    @{ Name = 'InteropSwapchainWarp'; Source = 'OptiScaler/with_dx12/tests/InteropSwapchainWarpTests.cpp'; Libraries = 'd3d11.lib d3d12.lib dxgi.lib user32.lib' },
    @{ Name = 'NativeProducerCpuTiming'; Source = 'OptiScaler/runtime/tests/NativeProducerCpuTimingTests.cpp' },
    @{ Name = 'NativePrepGpuTiming'; Source = 'OptiScaler/runtime/tests/NativePrepGpuTimingTests.cpp'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'StarRailResidencyPolicy'; Source = 'OptiScaler/upscalers/tests/StarRailResidencyPolicyTests.cpp' },
    @{ Name = 'NrResident'; Source = 'OptiScaler/runtime/tests/NrResidentTests.cpp' },
    @{ Name = 'NrResidentConsumer'; Source = 'OptiScaler/runtime/tests/NrResidentConsumerTests.cpp'; StubInclude = 'OptiScaler/runtime/tests/nr-resident/stubs' },
    @{ Name = 'FenceCompletion'; Source = 'OptiScaler/runtime/tests/FenceCompletionTests.cpp' },
    @{ Name = 'CpuMappingTransactions'; Source = 'OptiScaler/runtime/tests/CpuMappingTransactionsTests.cpp' },
    @{ Name = 'CpuChangedByteRanges'; Source = 'OptiScaler/runtime/tests/CpuChangedByteRangesTests.cpp' },
    @{ Name = 'CpuIndexBounds'; Source = 'OptiScaler/runtime/tests/CpuIndexBoundsTests.cpp' },
    @{ Name = 'HookCpuTiming'; Source = 'OptiScaler/runtime/tests/HookCpuTimingTests.cpp'; AdditionalSource = 'OptiScaler/runtime/HookCpuTiming.cpp' },
    @{ Name = 'InputHealthLog'; Source = 'OptiScaler/menu/tests/InputHealthLogTests.cpp'; CheckNoWindowsHeaders = $true },
    @{ Name = 'PipelineTiming'; Source = 'OptiScaler/runtime/tests/PipelineTimingTests.cpp' },
    @{ Name = 'CallerCpuTrace'; Source = 'OptiScaler/upscalers/tests/CallerCpuTraceTests.cpp' },
    @{ Name = 'HoYoShadeFilterTimingWarp'; Source = 'OptiScaler/runtime/tests/HoYoShadeFilterTimingWarpTests.cpp'; Libraries = 'd3d12.lib dxgi.lib' },
    @{ Name = 'DeferredDestroy'; Source = 'OptiScaler/runtime/tests/DeferredDestroyTests.cpp' },
    @{ Name = 'HookTimingPublication'; Source = 'OptiScaler/runtime/tests/HookTimingPublicationTests.cpp'; AdditionalSource = 'OptiScaler/runtime/HookCpuTiming.cpp' },
    @{ Name = 'Dx11SharedRead'; Source = 'OptiScaler/runtime/tests/Dx11SharedReadTests.cpp'; Libraries = 'd3d11.lib d3d12.lib dxgi.lib' },
    @{ Name = 'Dx11RasterBindings'; Source = 'OptiScaler/runtime/tests/Dx11RasterBindingsTests.cpp'; Libraries = 'd3d11.lib d3dcompiler.lib' },
    @{ Name = 'DlssgTelemetry'; Source = 'OptiScaler/runtime/tests/DlssgTelemetryTests.cpp' },
    @{ Name = 'LoaderStartupContext'; Source = 'OptiScaler/runtime/tests/LoaderStartupContextTests.cpp' },
    @{ Name = 'PluginStartupGate'; Source = 'OptiScaler/runtime/tests/PluginStartupGateTests.cpp' },
    @{ Name = 'UpscalerFrameParameters'; Source = 'OptiScaler/inputs/FG/tests/UpscalerFrameParametersTests.cpp' },
    @{ Name = 'SceneGuideContract'; Source = 'OptiScaler/dlssnr/tests/nr_scene_guide_contract.cpp' },
    @{ Name = 'NrDetailContinuity'; Source = 'OptiScaler/dlssnr/tests/nr_detail_history_continuity.cpp' },
    @{ Name = 'NrNativeDetailHost'; Source = 'OptiScaler/dlssnr/tests/nr_native_detail_host.cpp'; StubInclude = 'OptiScaler/runtime/tests/nr-resident/stubs' },
    @{ Name = 'NrModelChainHistory'; Source = 'OptiScaler/dlssnr/tests/nr_model_chain_history.cpp' },
    @{ Name = 'NrDepthOrientation'; Source = 'OptiScaler/dlssnr/tests/nr_depth_orientation.cpp' },
    @{ Name = 'NrReconfiguration'; Source = 'OptiScaler/dlssnr/tests/nr-reconfiguration/fixture.cpp' },
    @{ Name = 'DlssgOptionsPolicy'; Source = 'OptiScaler/framegen/dlssg/tests/DlssgOptionsPolicyTests.cpp' },
    @{ Name = 'HookCpuProcessOverride'; Source = 'OptiScaler/runtime/tests/hook_cpu_process_override.cpp'; ProcessEnvironment = $true }
)

$SuiteName = @($SuiteName | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Scope = @($Scope | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

function Resolve-SuiteDomain([hashtable]$s) {
    $src = $s.Source.Replace('\', '/')
    if ($src -like 'OptiScaler/mods/zzmi/*') { return 'ZZMI' }
    if ($src -like 'OptiScaler/mods/gimi/*') { return 'MI' }
    if ($src -like 'OptiScaler/framegen/*' -or $src -like 'OptiScaler/hooks/*' -or $s.Name -match 'Dlssg|Fg|Reflex|StarRail') { return 'FG' }
    if ($src -like 'OptiScaler/menu/*') { return 'Menu' }
    if ($src -like 'OptiScaler/dlssnr/*' -or $src -like 'OptiScaler/shaders/dlssnr/*' -or $s.Name -match '^Nr|Nvfp4|Guide') { return 'NR' }
    if ($src -like 'OptiScaler/with_dx12/*' -or $src -like 'OptiScaler/wrapped/*' -or $s.Name -match 'Interop|Swapchain|Dx11OutputCopy') { return 'Interop' }
    if ($src -like 'OptiScaler/inputs/taa/*') { return 'TAA' }
    return 'Runtime'
}

if ($SuiteName.Count) {
    $unknown = @($SuiteName | Where-Object { $_ -notin $suites.Name })
    if ($unknown.Count) { throw "Unknown CPU suite: $($unknown -join ', ')" }
    $suites = @($suites | Where-Object { $_.Name -in $SuiteName })
} elseif ($Scope.Count -and ('All' -notin $Scope)) {
    $selectedDomains = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    foreach ($sc in $Scope) {
        if ($sc -eq 'Changed') {
            $changedFiles = @(& git -C $root status --porcelain | ForEach-Object { if ($_.Length -gt 3) { $_.Substring(3).Trim() } })
            foreach ($cf in $changedFiles) {
                $p = $cf.Replace('\', '/')
                if ($p -like 'OptiScaler/mods/zzmi/*') { $null = $selectedDomains.Add('ZZMI') }
                elseif ($p -like 'OptiScaler/mods/gimi/*') { $null = $selectedDomains.Add('MI') }
                elseif ($p -like 'OptiScaler/framegen/*' -or $p -like 'OptiScaler/hooks/*') { $null = $selectedDomains.Add('FG') }
                elseif ($p -like 'OptiScaler/menu/*') { $null = $selectedDomains.Add('Menu') }
                elseif ($p -like 'OptiScaler/dlssnr/*' -or $p -like 'OptiScaler/shaders/dlssnr/*') { $null = $selectedDomains.Add('NR') }
                elseif ($p -like 'OptiScaler/with_dx12/*' -or $p -like 'OptiScaler/wrapped/*') { $null = $selectedDomains.Add('Interop') }
                elseif ($p -like 'OptiScaler/inputs/taa/*') { $null = $selectedDomains.Add('TAA') }
                elseif ($p -like 'OptiScaler/*') { $null = $selectedDomains.Add('Runtime') }
            }
            if ($selectedDomains.Count -eq 0) { $null = $selectedDomains.Add('Core') }
        } elseif ($sc -eq 'Core') {
            $null = $selectedDomains.Add('Core')
        } else {
            $null = $selectedDomains.Add($sc)
        }
    }
    if ($selectedDomains.Contains('Core')) {
        $coreNames = @('PipelineTiming', 'DeferredDestroy', 'DlssgOptionsPolicy', 'StarRailResidencyPolicy', 'InteropSwapchainPolicy', 'MiKeyInput', 'FrameOutputRate', 'FgRuntimeStatus', 'F6InputPolicy')
        $suites = @($suites | Where-Object { $_.Name -in $coreNames -or $selectedDomains.Contains((Resolve-SuiteDomain $_)) })
    } else {
        $suites = @($suites | Where-Object { $selectedDomains.Contains((Resolve-SuiteDomain $_)) })
    }
}

if ($Fast) {
    $suites = @($suites | Where-Object { $_.Name -notlike '*Warp*' -and $_.Name -ne 'ZzmiDx12MeshWarp' })
    $SkipSharedRegression = $true
}

Write-Output ("Running {0} suite(s) (Fast={1}, MaxParallel={2}, Scope={3})" -f $suites.Count, [bool]$Fast, $MaxParallel, ($Scope -join ','))
$runTimer = [Diagnostics.Stopwatch]::StartNew()

if ('Dx11ShaderOwnership' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/upscalers/tests/upstream-absorption/prepare.py')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract current shader ownership implementation' }
}
if ('Dx11BackendBinding' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/upscalers/tests/backend-binding/prepare.py')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract actual DX11 backend/source binding' }
}
if ('UeLowLatencyTick' -in $suites.Name) {
    $declarations = Get-Content -Raw -LiteralPath (Join-Path $root 'OptiScaler/low_latency/input/input_common.h')
    $results = [regex]::Match($declarations, '(?ms)^enum class InputResult : uint32_t\s*\{.*?^\};')
    $tick = Get-Content -Raw -LiteralPath (Join-Path $root 'OptiScaler/low_latency/input/input_uell.cpp')
    $implementation = [regex]::Match($tick, '(?ms)^static bool IsUeInputError\b.+\z')
    if (!$results.Success -or !$implementation.Success) { throw 'Cannot extract current UE tick implementation' }
    Set-Content -LiteralPath (Join-Path $output 'UeLowLatencyTickProduction.inl') -Value $implementation.Value -Encoding utf8
    Set-Content -LiteralPath (Join-Path $output 'UeInputResultProduction.inl') -Value $results.Value -Encoding utf8
}
if ('DescriptorHeapRangesWarp' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/resource_tracking/tests/prepare_descriptor_heap_ranges.py')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract current descriptor heap registration and lookup' }
}
if ('FgHandoffWarp' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/with_dx12/tests/fg-handoff/prepare.py')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract FG queue/guide handoff implementation' }
    & $Python -B (Join-Path $root 'OptiScaler/with_dx12/tests/fg-handoff/check_wiring.py')
    if ($LASTEXITCODE -ne 0) { throw 'FG queue/guide handoff wiring failed' }
}
if ('FgScAllocatorWarp' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/framegen/dlssg/tests/prepare_sc_allocator.py')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract DLSSG swapchain allocator ownership' }
}
if ('BridgeRetirementWarp' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/upscalers/tests/bridge-retirement/prepare.py')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract bridge recording retirement implementation' }
}
if ('Dx11ContextRebindWarp' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/with_dx12/tests/context-rebind/prepare.py')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot verify and extract the DX11 context rebind' }
}
if ('Dx11OutputCopy' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/with_dx12/tests/output-copy/prepare.py')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract current DX11 output copy implementation' }
}
if ('Nvfp4DispatchAdmission' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/dlssnr/tests/nvfp4/prepare_admission.py')
    if ($LASTEXITCODE -ne 0) { throw 'NVFP4 full-model admission must precede GPU state changes' }
}
if ('NrReconfiguration' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/dlssnr/tests/nr-reconfiguration/prepare.py') --emit
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract current NR reconfiguration implementation' }
}
if ('NrDeferredContract' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/shaders/dlssnr/tests/deferred-contract/prepare.py') (Join-Path $root 'OptiScaler/shaders/dlssnr/DlssNr_DeferredSr.inl') $output
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract current deferred colour transaction' }
}
if ('NrColourTransaction' -in $suites.Name -or 'NrLayerLookWarp' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/shaders/dlssnr/tests/colour-transaction/prepare.py')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract current colour transaction implementation' }
}
if ('NrDeferredLifetime' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/shaders/dlssnr/tests/deferred-lifetime/prepare.py') $output
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract deferred ownership / scratch / mask demand' }
}
if ('GuideCaptureWarp' -in $suites.Name -or 'GuidePreviewWarp' -in $suites.Name -or 'MenuPreviewOutput' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/runtime/tests/prepare_guide_capture_hooks.py') (Join-Path $output 'GuideCaptureHooksProduction.inl')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract current guide capture submission wrappers' }
}

if ('MenuPreviewOutput' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/menu/tests/test_preview_output_wiring.py')
    if ($LASTEXITCODE -ne 0) { throw 'Menu preview output wiring failed' }
}

if ('ProviderOutputLifecycle' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/wrapped/tests/prepare_provider_output_lifecycle.py') (Join-Path $output 'ProviderOutputLifecycleProduction.inl')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot extract physical output lifecycle' }
}

if ('LookControls' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/menu/tests/look-controls/prepare.py')
    if ($LASTEXITCODE -ne 0) { throw 'Cannot prepare production Look controls fixture' }
}

if ('ZzmiDx12MeshWarp' -in $suites.Name) {
    & $Python -B (Join-Path $root 'OptiScaler/menu/tests/test_zzmi_inspector.py')
    if ($LASTEXITCODE -ne 0) { throw 'ZZMI inspector wiring failed' }
}

if ('ResourceFlipWarp' -in $suites.Name) {
    & (Join-Path $root 'OptiScaler/shaders/resource_flip/Generate-RFShader.ps1') -CheckOnly
}

if (@($suites | Where-Object Name -eq 'GuideOrientation').Count) {
    $configSource = [IO.File]::ReadAllText((Join-Path $root 'OptiScaler/Config.h'))
    $begin = $configSource.IndexOf('enum HasDefaultValue')
    $end = $configSource.IndexOf('constexpr inline int UnboundKey')
    if ($begin -lt 0 -or $end -le $begin) { throw 'Cannot extract current CustomOptional' }
    [IO.File]::WriteAllText((Join-Path $output 'GuideOrientationConfigBase.h'), $configSource.Substring($begin, $end-$begin))
}

$parallelSuites = @($suites | Where-Object { !$_.ContainsKey('ProcessEnvironment') })
$serialSuites = @($suites | Where-Object { $_.ContainsKey('ProcessEnvironment') })

$runSuiteBlock = {
    param($suite, $root, $output, $sdk, $streamline, $include, $simpleini, $Python)
    Set-StrictMode -Version Latest
    $ErrorActionPreference = 'Stop'
    $PSNativeCommandUseErrorActionPreference = $false
    $source = Join-Path $root $suite.Source
    if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing CPU suite: $source" }
    $exe = Join-Path $output ($suite.Name + '.exe')
    $suiteOutput = Join-Path $output $suite.Name
    $null = [IO.Directory]::CreateDirectory($suiteOutput)
    $obj = $suiteOutput + '/'
    $sources = '"' + $source + '"'
    if ($suite.ContainsKey('AdditionalSource')) {
        foreach ($additionalSource in @($suite.AdditionalSource)) { $sources += ' "' + (Join-Path $root $additionalSource) + '"' }
    }
    $command = 'cl /nologo /I"{0}" /utf-8 /std:c++20 /EHsc /W4 /WX /Od /I"{1}" /I"{2}" /I"{6}" /I"{7}" /Fe:"{3}" /Fo:"{4}" {5}' -f (Join-Path $root 'OptiScaler'),$sdk,$streamline,$exe,$obj,$sources,$include,$simpleini
    if ($suite.ContainsKey('StubInclude')) {
        $stub = Join-Path $root $suite.StubInclude
        $command = $command.Replace('cl /nologo', ('cl /I"{0}" /nologo' -f $stub))
    }
    if ($suite.ContainsKey('Optimization')) { $command = $command.Replace('/Od ', ($suite.Optimization + ' ')) }
    if ($suite.ContainsKey('CompilerFlags')) { $command += ' ' + $suite.CompilerFlags }
    if ($suite.Name -eq 'ZzmiDx12MeshWarp') {
        $command += ' "{0}/OptiScaler/mods/zzmi/ZzmiSkinning.cpp"' -f $root
    }
    if ($suite.ContainsKey('CheckNoWindowsHeaders')) { $command += ' /sourceDependencies "' + $suiteOutput + '/"' }
    if ($suite.ContainsKey('Libraries')) { $command += ' /link ' + $suite.Libraries }
    $compileOut = & cmd.exe /d /s /c $command 2>&1
    if ($LASTEXITCODE -ne 0) {
        $compileOut | ForEach-Object { Write-Output "$_" }
        throw "CPU suite $($suite.Name) compile failed with exit $LASTEXITCODE"
    }
    if ($suite.ContainsKey('CheckNoWindowsHeaders')) {
        $dependencies = @(Get-ChildItem -LiteralPath $suiteOutput -Filter '*.json' -File)
        $sourceCount = 1
        if ($suite.ContainsKey('AdditionalSource')) { $sourceCount += @($suite.AdditionalSource).Count }
        if ($dependencies.Count -ne $sourceCount) { throw "Missing compiler dependency evidence for $($suite.Name)" }
        foreach ($dependency in $dependencies) {
            $compiled = Get-Content -LiteralPath $dependency.FullName -Raw | ConvertFrom-Json
            foreach ($header in $compiled.Data.Includes) {
                if ([IO.Path]::GetFileName($header) -match '^(windows|d3d.*|dxgi.*|unknwn)\.h$') {
                    throw "Portable language source $($compiled.Data.Source) imports $header"
                }
            }
        }
        Write-Output "$($suite.Name): all $sourceCount production/test translation units compile without Windows or graphics SDK headers"
    }
    if ($suite.ContainsKey('ProcessEnvironment')) {
        $previous = [Environment]::GetEnvironmentVariable('OPTISCALER_HOOK_CPU_TIMING', 'Process')
        try {
            foreach ($value in @($null, '0', '1', '10', 'true', '1 ', 'x', '12345')) {
                [Environment]::SetEnvironmentVariable('OPTISCALER_HOOK_CPU_TIMING', $value, 'Process')
                $expected = if ($value -ceq '1') { '1' } else { '0' }
                & $exe $expected
                if ($LASTEXITCODE -ne 0) { throw "Process override case failed: $value" }
            }
        } finally { [Environment]::SetEnvironmentVariable('OPTISCALER_HOOK_CPU_TIMING', $previous, 'Process') }
        Write-Output 'HookCpuProcessOverride: 8 fresh-process cases passed'
    } elseif ($suite.Name -eq 'GuidePairExport') {
        $fixture=Join-Path $suiteOutput 'pair-fixture.json'
        $fixOut = & $exe --write-fixture $fixture 2>&1
        $fixOut | ForEach-Object { Write-Output "$_" }
        if ($LASTEXITCODE -ne 0) { throw 'Guide pair cross-language fixture failed' }
        $previousFixture=[Environment]::GetEnvironmentVariable('F6_GUIDE_PAIR_FIXTURE','Process')
        try {
            $env:F6_GUIDE_PAIR_FIXTURE=$fixture
            $pyOut = & $Python -B (Join-Path $root 'tools/tests/test_f6_guide_pair.py') 2>&1
            $pyOut | ForEach-Object { Write-Output "$_" }
            if ($LASTEXITCODE -ne 0) { throw 'Guide pair cross-language parser checks failed' }
        } finally {
            [Environment]::SetEnvironmentVariable('F6_GUIDE_PAIR_FIXTURE',$previousFixture,'Process')
        }
    } elseif ($suite.Name -eq 'NrDetailHistoryRuntime') {
        $psOut = & (Join-Path $root 'OptiScaler/shaders/dlssnr/tests/detail-history-runtime/Run.ps1') -Executable $exe 2>&1
        $psOut | ForEach-Object { Write-Output "$_" }
        if ($LASTEXITCODE -ne 0) { throw 'NR history runtime lifetime checks failed' }
    } else {
        $suiteArgs = @(if ($suite.ContainsKey('ShaderArgument')) { Join-Path $root $suite.ShaderArgument })
        if ($suite.Name -in 'Fp8ManifestNoFallback','Fp8Dx12') {
            $suiteArgs = @([IO.Directory]::CreateTempSubdirectory('F6-Fp8Manifest-').FullName)
        }
        $exeOut = & $exe @suiteArgs 2>&1
        $exeOut | ForEach-Object { Write-Output "$_" }
        if ($LASTEXITCODE -ne 0) { throw "CPU suite $($suite.Name) failed with exit $LASTEXITCODE" }
        if ($suite.Name -eq 'ZzmiDx12MeshWarp') {
            $collarOut = & $exe --phoenix-collar (Join-Path $root 'configs/zenless-zone-zero/PhoenixBodyB/BodyB.ini') 2>&1
            $collarOut | ForEach-Object { Write-Output "$_" }
            if ($LASTEXITCODE) { throw 'Phoenix Body B package regression' }
            $kits = (Get-ItemProperty 'HKLM:/SOFTWARE/Microsoft/Windows Kits/Installed Roots').KitsRoot10
            $dxc = Get-ChildItem -Path (Join-Path $kits 'bin/10.*/x64/dxc.exe') -File |
                Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
            if (!$dxc) { throw 'Windows SDK x64 dxc.exe is required for the stripped DXIL case' }
            $vertex = Join-Path $suiteOutput 'stripped-input.dxil'
            $dxcOut = & $dxc.FullName -T vs_6_0 -E main -Qstrip_reflect -Fo $vertex (Join-Path $root 'OptiScaler/mods/zzmi/tests/stripped-input.hlsl') 2>&1
            $dxcOut | ForEach-Object { Write-Output "$_" }
            if ($LASTEXITCODE) { throw 'Could not compile the stripped DXIL vertex fixture' }
            $stripOut = & $exe --stripped-dxil $vertex 2>&1
            $stripOut | ForEach-Object { Write-Output "$_" }
            if ($LASTEXITCODE) { throw 'Stripped DXIL signature and binding range regression' }
        }
        if ($suite.Name -eq 'NrDetailHistoryWarp') {
            $negativeRoot = Join-Path $suiteOutput 'rolling-reference-negative'
            $null = [IO.Directory]::CreateDirectory($negativeRoot)
            $shaderRoot = Join-Path $root 'OptiScaler/shaders/dlssnr/precompile'
            $historyInputs = @('dlssnr_detail_history_test.hlsl','dlssnr_detail_reuse.hlsl','dlssnr_detail_history.hlsli','dlssnr_reconstruction.hlsli', 'dlssnr_illumination.hlsli','dlssnr_replace_curve.hlsli','dlssnr_scene_residual.hlsli','dlssnr_scene_signal.hlsli','dlssnr_game_colour.hlsli','dlssnr_pq.hlsli')
            foreach ($file in $historyInputs) {
                Copy-Item -LiteralPath (Join-Path $shaderRoot $file) -Destination (Join-Path $negativeRoot $file) -Force
            }
            $historyPath = Join-Path $negativeRoot 'dlssnr_detail_history.hlsli'
            $historySource = [IO.File]::ReadAllText($historyPath)
            $original = 'result.context = float4(transported ? birth : proxy.rgb, z);'
            if (!$historySource.Contains($original)) { throw 'History birth-reference negative no longer matches production' }
            [IO.File]::WriteAllText($historyPath,$historySource.Replace($original,'result.context = float4(proxy.rgb, z);'))
            $negativeLog = Join-Path $negativeRoot 'result.log'
            & $exe --shader (Join-Path $negativeRoot 'dlssnr_detail_history_test.hlsl') *> $negativeLog
            if ($LASTEXITCODE -ne 1 -or
                !(Select-String -LiteralPath $negativeLog -SimpleMatch 'FAIL: gradual appearance drift cannot carry an unrelated old edit' -Quiet)) {
                throw "History birth-reference negative did not detect the original defect; inspect $negativeLog"
            }
            Write-Output 'NR history rolling-reference mutation: original drift defect detected as expected'
            $adjacentRoot = Join-Path $suiteOutput 'adjacent-raw-negative'
            $null = [IO.Directory]::CreateDirectory($adjacentRoot)
            foreach ($file in $historyInputs) {
                Copy-Item -LiteralPath (Join-Path $shaderRoot $file) -Destination (Join-Path $adjacentRoot $file) -Force
            }
            $adjacentPath = Join-Path $adjacentRoot 'dlssnr_detail_history.hlsli'
            $adjacentSource = [IO.File]::ReadAllText($adjacentPath)
            $adjacentRead = 'const float3 adjacentRaw = t7.Load(int3(q, 0)).rgb;'
            if (!$adjacentSource.Contains($adjacentRead)) { throw 'Adjacent-raw negative no longer matches production' }
            [IO.File]::WriteAllText($adjacentPath, $adjacentSource.Replace($adjacentRead, 'const float3 adjacentRaw = context.rgb;'))
            $adjacentLog = Join-Path $adjacentRoot 'result.log'
            & $exe --shader (Join-Path $adjacentRoot 'dlssnr_detail_history_test.hlsl') *> $adjacentLog
            if ($LASTEXITCODE -ne 1 -or
                !(Select-String -LiteralPath $adjacentLog -SimpleMatch 'FAIL: short stability follows adjacent raw even when the long birth differs' -Quiet) -or
                !(Select-String -LiteralPath $adjacentLog -SimpleMatch 'FAIL: return to birth colour does not hide an adjacent-frame appearance change' -Quiet)) {
                throw "Adjacent-raw negative did not detect the original three-frame defect; inspect $adjacentLog"
            }
            Write-Output 'NR history adjacent-raw mutation: both three-frame regressions detected as expected'
        }
        if ($suite.Name -eq 'GuidePreviewWarp') {
            $previewOut = & $exe --producer-replay 2>&1
            $previewOut | ForEach-Object { Write-Output "$_" }
            if ($LASTEXITCODE -ne 0) { throw 'Preview first-use producer replay failed' }
        }
        if ($suite.Name -eq 'FgHandoffWarp') {
            foreach ($negative in @('--negative-queue', '--negative-guides', '--negative-handback', '--negative-input-handback')) {
                $negativeLog = Join-Path $suiteOutput ($negative.Substring(2) + '.log')
                & $exe $negative *> $negativeLog
                $expected = if ($negative -eq '--negative-queue') { 'SDK physical factory cannot overwrite source queue' } else { 'GPU snapshot uses the matching source frame at every pixel' }
                if ($LASTEXITCODE -ne 17 -or !(Select-String -LiteralPath $negativeLog -SimpleMatch $expected -Quiet)) {
                    throw "FG handoff negative escaped or failed for an unrelated reason: $negative; inspect $negativeLog"
                }
            }
            Write-Output 'FG handoff: old queue publication, delayed guide read and missing writer wait detected as expected'
        }
        if ($suite.Name -eq 'BridgeRetirementWarp') {
            $negativeLog = Join-Path $suiteOutput 'baseline.log'
            & $exe --baseline *> $negativeLog
            if ($LASTEXITCODE -ne 1 -or
                !(Select-String -LiteralPath $negativeLog -SimpleMatch 'released SR feature must close NR recording before model rebuild' -Quiet)) {
                throw "Bridge old-release baseline escaped; inspect $negativeLog"
            }
            Write-Output 'Bridge retirement: old release flow reproduced the pinned NR generation'
        }
        if ($suite.Name -eq 'NrReconfiguration') {
            foreach ($negative in @('--negative-gpu', '--negative-pending', '--negative-reset')) {
                $negOut = & $exe $negative 2>&1
                if ($LASTEXITCODE -ne 1) {
                    $negOut | ForEach-Object { Write-Output "$_" }
                    throw "NR retirement negative control escaped: $negative"
                }
            }
            Write-Output 'NR reconfiguration: three unsafe mutation controls failed as expected'
        }
    }
}

if ($parallelSuites.Count -gt 0) {
    if ($MaxParallel -gt 1 -and $parallelSuites.Count -gt 1) {
        $blockText = $runSuiteBlock.ToString()
        $results = @($parallelSuites | ForEach-Object -Parallel {
            $suiteItem = $_
            $outLines = [System.Collections.Generic.List[string]]::new()
            try {
                $fn = [scriptblock]::Create($using:blockText)
                & $fn $suiteItem $using:root $using:output $using:sdk $using:streamline $using:include $using:simpleini $using:Python | ForEach-Object {
                    $outLines.Add("$_")
                }
                [pscustomobject]@{ Name = $suiteItem.Name; Passed = $true; Output = $outLines.ToArray(); Error = $null }
            } catch {
                [pscustomobject]@{ Name = $suiteItem.Name; Passed = $false; Output = $outLines.ToArray(); Error = $_.Exception.Message }
            }
        } -ThrottleLimit $MaxParallel)
        foreach ($r in $results) {
            foreach ($line in $r.Output) { Write-Output $line }
        }
        $failed = @($results | Where-Object { !$_.Passed })
        if ($failed.Count -gt 0) {
            foreach ($f in $failed) {
                Write-Error ("FAIL [{0}]: {1}" -f $f.Name, $f.Error) -ErrorAction Continue
            }
            throw ("{0} suite(s) failed: {1}" -f $failed.Count, (($failed | ForEach-Object Name) -join ', '))
        }
    } else {
        foreach ($suite in $parallelSuites) {
            & $runSuiteBlock $suite $root $output $sdk $streamline $include $simpleini $Python
        }
    }
}
foreach ($suite in $serialSuites) {
    & $runSuiteBlock $suite $root $output $sdk $streamline $include $simpleini $Python
}

Write-Output ("PASS: {0} suite(s) finished in {1:N1}s" -f $suites.Count, $runTimer.Elapsed.TotalSeconds)

if ($SkipSharedRegression -or ($Scope.Count -and ('All' -notin $Scope))) {
    Write-Output 'Selected suites passed; shared regression skipped.'
    exit 0
}

& $Python -B (Join-Path $root 'OptiScaler/inputs/taa/tests/test_hook_writeback.py')
if ($LASTEXITCODE -ne 0) { throw 'TAA Map/Unmap staging writeback checks failed' }
& $Python -B (Join-Path $root 'OptiScaler/inputs/taa/tests/test_hook_writeback.py') --negative-old-order
if ($LASTEXITCODE -ne 0) { throw 'TAA old staging writeback order negative control escaped' }

& $Python -B (Join-Path $root 'OptiScaler/inputs/FG/tests/test_upscaler_frame_wiring.py')
if ($LASTEXITCODE -ne 0) { throw "Input wiring checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/framegen/dlssg/tests/GuideFgWiringTests.py')
if ($LASTEXITCODE -ne 0) { throw "FG guide observation checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/framegen/dlssg/tests/test_fg_preview_admission.py')
if ($LASTEXITCODE -ne 0) { throw "FG preview admission checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/framegen/dlssg/tests/check-zzz-frame-wiring.py')
if ($LASTEXITCODE -ne 0) { throw "ZZZ production wiring checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/framegen/tests/test_guide_orientation_wiring.py')
if ($LASTEXITCODE -ne 0) { throw "FG orientation wiring checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/with_dx12/tests/test_interop_swapchain_policy.py')
if ($LASTEXITCODE -ne 0) { throw "Interop swapchain wiring checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/framegen/dlssg/tests/check-dlssg-options-wiring.py')
if ($LASTEXITCODE -ne 0) { throw "FG option wiring checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/dlssnr/tests/test_direct_dlss_scene_wiring.py')
if ($LASTEXITCODE -ne 0) { throw "Direct DLSS scene wiring checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/dlssnr/tests/check_detail_history_continuity.py')
if ($LASTEXITCODE -ne 0) { throw "NR detail history continuity checks failed with exit $LASTEXITCODE" }



& $Python -B (Join-Path $root 'OptiScaler/hooks/tests/test_fg_sdk_present_timing.py') --cpu
if ($LASTEXITCODE -ne 0) { throw "SDK Present observation checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/hooks/tests/test_fg_source_scheduling.py') --cpu
if ($LASTEXITCODE -ne 0) { throw "FG source pacing/query/latency checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/hooks/tests/test_dlssg_state_observation.py')
if ($LASTEXITCODE -ne 0) { throw "DLSSG state observation ABI/LastError checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/framegen/tests/test_runtime_output_observation.py')
if ($LASTEXITCODE -ne 0) { throw "FG runtime output observation checks failed with exit $LASTEXITCODE" }

& (Join-Path $root 'tools/tests/Test-F6DisplayTiming.ps1')
if ($LASTEXITCODE -ne 0) { throw "Display event parser checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/hooks/tests/test_fg_reflex_ownership.py')
if ($LASTEXITCODE -ne 0) { throw "FG Reflex source/output ownership checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/hooks/tests/test_starrail_gap_suppression.py')
if ($LASTEXITCODE -ne 0) { throw 'StarRail production gap suppression checks failed' }
$suppressionNegativeLog = Join-Path $output 'StarRailGapSuppression/negative-no-cleanup.log'
& $Python -B (Join-Path $root 'OptiScaler/hooks/tests/test_starrail_gap_suppression.py') --negative-no-cleanup *> $suppressionNegativeLog
if ($LASTEXITCODE -ne 17 -or !(Select-String -LiteralPath $suppressionNegativeLog -SimpleMatch 'failure/exception revokes both configuration ACKs' -Quiet)) {
    throw "StarRail suppression cleanup negative escaped or failed for an unrelated reason; inspect $suppressionNegativeLog"
}

& $Python -B (Join-Path $root 'OptiScaler/with_dx12/tests/test_interop_copy_retirement.py') --cpu
if ($LASTEXITCODE -ne 0) { throw "Interop copy reader retirement checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/with_dx12/tests/run_interop_reader_warp.py') --output (Join-Path $output 'InteropReaderWarp')
if ($LASTEXITCODE -ne 0) { throw "Interop shared reader WARP checks failed with exit $LASTEXITCODE" }





& $Python -B (Join-Path $root 'OptiScaler/runtime/tests/test_observed_settings.py')
if ($LASTEXITCODE -ne 0) { throw "Observed settings checks failed with exit $LASTEXITCODE" }

& $Python -B (Join-Path $root 'OptiScaler/upscalers/tests/test_dx11_release_retirement.py')
if ($LASTEXITCODE -ne 0) { throw 'DX11 release retirement checks failed' }
$releaseNegativeLog = Join-Path $output 'Dx11ReleaseRetirement/negative.log'
& $Python -B (Join-Path $root 'OptiScaler/upscalers/tests/test_dx11_release_retirement.py') --negative-skip-retirement *> $releaseNegativeLog
if ($LASTEXITCODE -ne 1 -or !(Select-String -LiteralPath $releaseNegativeLog -SimpleMatch 'FAIL 5:' -Quiet)) {
    throw "DX11 release retirement negative escaped or failed for an unrelated reason; inspect $releaseNegativeLog"
}
# The negative process has the expected failure code; do not export it as the
# result of the otherwise successful shared regression script.
$global:LASTEXITCODE = 0
