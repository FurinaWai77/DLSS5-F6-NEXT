#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Artifact,
    [string]$OutputRoot,
    [ValidateSet('Genshin','StarRail','ZZZ')][string]$Game='Genshin',
    [ValidateSet('native','wrapped','interop','interop-wrapped')][string[]]$Routes=@('native','wrapped'),
    [ValidateSet('draw','indexed','instanced','original','reject','binding-refusal','binding-restore','binding-foreign','check-unregistered','check-vertex','check-restored','filter-restore','hash-miss','disabled','skip-only','package-unrelated-draw','partial','parameters','parameters-partial','parameters-present','private-targets-present','private-depth-recopy','draw-time','exact','exact-present','ordered','ordered-map','ordered-failure','keys','taa','healthbar','srmi-backbuffer','srmi-mesh','srmi-dispatch','srmi-dispatch-resize','srmi-coverage','vodyanitsa','vodyanitsa-package','vodyanitsa-package-pair','vodyanitsa-package-outfit','vodyanitsa-package-outfit-churn','vodyanitsa-package-outfit-refusal','vodyanitsa-package-outfit-model','vodyanitsa-package-outfit-so-range','vodyanitsa-package-outfit-so-pressure','vodyanitsa-package-skinning','vodyanitsa-package-skinning-tbuffer','vodyanitsa-package-skinning-gs-marker','vodyanitsa-package-skinning-motion','vodyanitsa-package-skinning-existing-so','vodyanitsa-clear-state','vodyanitsa-creation-rebind','vodyanitsa-runtime-command-list','vodyanitsa-default','vodyanitsa-default-bc7','vodyanitsa-texture-mips','vodyanitsa-texture-budget','vodyanitsa-texture-churn','vodyanitsa-texture-live','vodyanitsa-layout-live','vodyanitsa-shader-live','vodyanitsa-pipeline-recovery','duplicate-group','startup-command-list',
        'vodyanitsa-package-skinning-default-unwritten','vodyanitsa-package-skinning-default-same','vodyanitsa-package-skinning-default-changed','vodyanitsa-package-skinning-default-partial','vodyanitsa-package-skinning-default-no-initial','vodyanitsa-package-writer-transition','vodyanitsa-package-writer-single-instance','vodyanitsa-package-writer-domain',
        'check-view-alias','cold-index-window','texture-stream','texture-stream-mi','texture-stream-order','texture-stream-reverse','texture-stream-real','texture-stream-mips','texture-stream-off')][string[]]$Cases=@('draw','indexed','instanced','original','reject','hash-miss','disabled','skip-only','package-unrelated-draw','partial','parameters','parameters-partial','parameters-present','draw-time','exact','exact-present','ordered','ordered-map','ordered-failure','keys','duplicate-group'),
    [string]$DlssRuntime,
    [string]$HealthbarSource,
    [string]$GimiHostRoot,
    [string]$GimiModsRoot,
    [string]$BundledMiHost,
    [string]$VodyanitsaSource,
    [string]$OdetteSource,
    [string]$SrmiSource,
    [string]$SrmiCaller,
    [switch]$ProbeCreationOverlap,
    [switch]$ProbeDispatchPreflight,
    [switch]$ProbeDispatchMotion,
    [switch]$ProbeDispatchPressure,
    [switch]$ProbeDispatchMaterialFallback,
    [switch]$DispatchMaterialContentionSucceeds,
    [ValidateSet('before','after')][string]$CreationWindow,
    [string]$StreamDds,
    [string]$StreamStorageRuntime,
    [string]$StreamMiniIni,
    [switch]$UseFullSrmiPackage,
    [switch]$UseRememberedSelection,
    [switch]$UseStaleRememberedHost,
    [switch]$HardLinkImmutableInputs,
    [string]$ReplayHost,
    [ValidatePattern('^[0-9a-fA-F]{64}$')][string]$ExpectedReplayHostSha256,
    [ValidateSet('dlss','dlss_12')][string]$Backend='dlss_12',
    [string]$DevCmd='D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if ($CreationWindow -and ($Game -ne 'Genshin' -or $Cases.Count -ne 1 -or $Cases[0] -ne 'package-unrelated-draw')) { throw 'CreationWindow requires the Genshin package-unrelated-draw case' }
$dll=(Get-Item -LiteralPath $Artifact).FullName
$hash=(Get-FileHash -LiteralPath $dll).Hash
$output=if($OutputRoot){[IO.Path]::GetFullPath($OutputRoot)}else{Join-Path $root 'build/mi-raster-tests'}
function Set-FixtureInput([string]$Source,[string]$Target) {
    if ($HardLinkImmutableInputs -and [IO.Path]::GetPathRoot($Source) -eq [IO.Path]::GetPathRoot($Target)) {
        if (!(Test-Path -LiteralPath $Target)) {$null=New-Item -ItemType HardLink -Path $Target -Target $Source}
    } else {
        Copy-Item -LiteralPath $Source -Destination $Target -Force
    }
}
$null=[IO.Directory]::CreateDirectory($output)
$inputs=Join-Path $output 'inputs';$null=[IO.Directory]::CreateDirectory($inputs)
$fixtureDll=Join-Path $inputs 'OptiScaler.dll'
if(!(Test-Path -LiteralPath $fixtureDll)){Set-FixtureInput $dll $fixtureDll}
if((Get-FileHash -LiteralPath $fixtureDll).Hash -ne $hash){throw 'OutputRoot contains a different artifact; select a new OutputRoot'}
$modAsi = Join-Path (Split-Path -Parent $dll) 'F6Mod.asi'
$modAsiHash = if (Test-Path -LiteralPath $modAsi -PathType Leaf) { (Get-FileHash -LiteralPath $modAsi).Hash }
$exe=Join-Path $output 'MiRasterHost.exe'
$command='call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /Od /I"{1}/OptiScaler" /I"{1}/OptiScaler/include" /Fe:"{2}" /Fo:"{3}/" "{1}/OptiScaler/mods/gimi/tests/raster_host.cpp" /link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib shell32.lib ole32.lib uuid.lib "{1}/OptiScaler/library/detours/detours.lib"' -f $DevCmd,$root,$exe,$output
if ([bool]$ReplayHost -ne [bool]$ExpectedReplayHostSha256) {throw 'A replay host requires both path and SHA256'}
if ($ReplayHost) {
    if ((Get-FileHash -LiteralPath $ReplayHost).Hash -ne $ExpectedReplayHostSha256 -or (Test-Path -LiteralPath $exe)) {throw 'Replay host hash changed or output already exists'}
    Copy-Item -LiteralPath $ReplayHost -Destination $exe
    if ((Get-FileHash -LiteralPath $exe).Hash -ne $ExpectedReplayHostSha256) {throw 'Copied replay host changed'}
} else {
    & cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
    if($LASTEXITCODE -ne 0){Get-Content -LiteralPath (Join-Path $output 'compile.log');throw 'MI raster host compilation failed'}
}
$results=@()
if ($Cases -contains 'cold-index-window' -and ($Game -ne 'Genshin' -or @($Routes -like 'interop*').Count)) {
    throw 'cold-index-window requires Genshin and a native DX11 route'
}
if ($SrmiCaller -and ($Game -ne 'StarRail' -or $Cases.Count -ne 1 -or $Cases[0] -ne 'srmi-dispatch-resize')) {
    throw 'A captured SRMI caller requires the StarRail srmi-dispatch-resize fixture'
}
if ($ProbeCreationOverlap -and ($Game -ne 'StarRail' -or $Cases.Count -ne 1 -or $Cases[0] -ne 'srmi-dispatch-resize')) {
    throw 'Creation overlap requires the StarRail srmi-dispatch-resize fixture'
}
if ($ProbeDispatchPreflight -and (!$SrmiCaller -or $ProbeCreationOverlap)) {
    throw 'Dispatch preflight requires a captured four-weight batch and a separate run from creation overlap'
}
if ($ProbeDispatchMotion -and (!$SrmiCaller -or $ProbeCreationOverlap -or $ProbeDispatchPreflight)) {
    throw 'Dispatch motion requires a separate captured four-weight batch run'
}
if ($ProbeDispatchMaterialFallback -and (!$SrmiCaller -or $Routes.Count -ne 1 -or $Routes[0] -ne 'native' -or
        $ProbeCreationOverlap -or $ProbeDispatchPreflight -or $ProbeDispatchMotion -or $ProbeDispatchPressure)) {
    throw 'Dispatch material fallback requires a separate native WARP run with a captured four-weight batch'
}
if ($DispatchMaterialContentionSucceeds -and !$ProbeDispatchMaterialFallback) {
    throw 'DispatchMaterialContentionSucceeds requires ProbeDispatchMaterialFallback'
}
if ($UseFullSrmiPackage -and ($Game -ne 'StarRail' -or $Cases.Count -ne 1 -or $Cases[0] -ne 'srmi-mesh' -or !$GimiHostRoot -or !$GimiModsRoot)) {
    throw 'Full SRMI requires -Game StarRail -Cases srmi-mesh and the original GimiHostRoot and GimiModsRoot'
}
if ($UseStaleRememberedHost -and (!$UseRememberedSelection -or @($Cases | Where-Object {$_ -notlike 'vodyanitsa-package*'}).Count)) {
    throw 'UseStaleRememberedHost requires remembered package mode'
}
if ($BundledMiHost -and ($Game -eq 'ZZZ' -or $Cases.Count -ne 1 -or $Cases[0] -ne 'package-unrelated-draw')) {
    throw 'Bundled DX11 MI requires one package-unrelated-draw case for Genshin or StarRail'
}
if ($Cases -contains 'healthbar' -and (!$HealthbarSource -or $Game -ne 'ZZZ')) { throw 'healthbar requires -Game ZZZ and the original HealthbarSource directory' }
$modInputs=@()
if ($StreamMiniIni) {
    if ($Cases.Count -ne 1 -or $Cases[0] -ne 'texture-stream-mi') {
        throw 'StreamMiniIni requires -Cases texture-stream-mi'
    }
    $StreamMiniIni=(Get-Item -LiteralPath $StreamMiniIni).FullName
    $sample=Join-Path (Split-Path -Parent $StreamMiniIni) 'Character_Boy_Sword_BennettCostumeSummer_Tex_Body.png'
    $modInputs=@(foreach ($file in $StreamMiniIni,$sample) {
        [pscustomobject]@{Path=$file;SHA256=(Get-FileHash -LiteralPath $file).Hash}
    })
}
$markerHost=''
if ($Cases -like 'vodyanitsa*') {
    if (!$GimiHostRoot -or !$VodyanitsaSource -or $Game -ne 'Genshin') { throw 'vodyanitsa requires -Game Genshin, -GimiHostRoot (d3dx.ini), and -VodyanitsaSource (MOD folder)' }
    $GimiHostRoot=(Get-Item -LiteralPath $GimiHostRoot).FullName
    $VodyanitsaSource=(Get-Item -LiteralPath $VodyanitsaSource).FullName
    $reference=Join-Path $VodyanitsaSource 'VodyanitsaFaceADiffuse.dds'
    $outfitFiles=@('VodyanitsaUpperbodyDDiffuse.dds','VodyanitsaUpperbodyPosition.buf','VodyanitsaUpperbodyD.ib')
    $streamFiles=@('VodyanitsaUpperbodyFDiffuse.dds','VodyanitsaUpperbodyPosition.buf','VodyanitsaUpperbodyF.ib')
    $skinFiles=$streamFiles+@('VodyanitsaUpperbodyBlend.buf')
    $modelFiles=@(foreach($mesh in 'Hair','Eye','Head','Accessory','Upperbody','Lowerbody'){"Vodyanitsa${mesh}Position.buf"})
    $modelFiles+=@(foreach($part in 'HairA','EyeA','HeadA','AccessoryA','UpperbodyA','UpperbodyB','UpperbodyD','UpperbodyF','LowerbodyA','LowerbodyC'){
        "Vodyanitsa$part.ib"; "Vodyanitsa${part}Diffuse.dds"
    })
    $modIni=Join-Path $VodyanitsaSource 'Vodyanitsa.ini'
    $modNamespace=[IO.Path]::GetRelativePath((Split-Path -Parent $GimiHostRoot),$modIni).Replace('/','\')
    $originalInputs=@($GimiHostRoot,$modIni,$reference)
    if ($Cases -like 'vodyanitsa-package-outfit*') {
        $originalInputs+=@(if ($Cases -contains 'vodyanitsa-package-outfit-model') {$modelFiles}
            if (@($Cases | Where-Object { $_ -like 'vodyanitsa-package-outfit*' -and $_ -notlike 'vodyanitsa-package-outfit-so-*' -and $_ -ne 'vodyanitsa-package-outfit-model' }).Count) {$outfitFiles}
            if ($Cases -like 'vodyanitsa-package-outfit-so-*') {$streamFiles}
            if ($Cases -contains 'vodyanitsa-package-outfit-so-range') {$outfitFiles}) |
            Sort-Object -Unique | ForEach-Object {Join-Path $VodyanitsaSource $_}
    }
    if (($Cases -like 'vodyanitsa-package-skinning*') -or ($Cases -like 'vodyanitsa-package-writer-*')) {
        $originalInputs+=@($skinFiles | ForEach-Object {Join-Path $VodyanitsaSource $_})
    }
    if ($Cases -contains 'vodyanitsa-package-pair') {
        if (!$OdetteSource -or !$GimiModsRoot) { throw 'vodyanitsa-package-pair requires -OdetteSource and -GimiModsRoot' }
        $OdetteSource=(Get-Item -LiteralPath $OdetteSource).FullName
        $odetteFiles=@('OdetteBodyPosition.buf','OdetteBodyA.ib','OdetteBodyADiffuse.dds',
            'OdetteHairPosition.buf','OdetteHairA.ib','OdetteHairADiffuse.dds',
            'OdetteEyePosition.buf','OdetteEyeA.ib','OdetteEyeADiffuse.dds')
        $originalInputs+=@($outfitFiles | ForEach-Object {Join-Path $VodyanitsaSource $_})
        $originalInputs+=@(($odetteFiles + 'Odette.ini') | ForEach-Object {Join-Path $OdetteSource $_})
    }
    $originalInputs=$originalInputs | Sort-Object -Unique
    $modInputs=@(foreach ($file in $originalInputs) {
        [pscustomobject]@{Path=$file;SHA256=(Get-FileHash -LiteralPath $file).Hash}
    })
    if ($Cases -contains 'vodyanitsa-package-skinning-gs-marker') {
        $fixtureHostDir=Join-Path $inputs 'marker-host'
        $null=[IO.Directory]::CreateDirectory($fixtureHostDir)
        $originalCore=Join-Path (Split-Path -Parent $GimiHostRoot) 'GIMI'
        Copy-Item -LiteralPath $originalCore -Destination $fixtureHostDir -Recurse -Force
        $markerHost=Join-Path $fixtureHostDir 'd3dx.ini'
        $hostText=[IO.File]::ReadAllText($GimiHostRoot)
        $modsContainer=(Get-Item -LiteralPath $GimiModsRoot).FullName
        $hostText=[regex]::Replace($hostText,'(?m)^include_recursive\s*=[^\r\n]*',
            [System.Text.RegularExpressions.MatchEvaluator]{param($m) "include_recursive = $modsContainer"})
        [IO.File]::WriteAllText($markerHost,$hostText,[Text.UTF8Encoding]::new($false))
    }
}
foreach($route in $Routes){foreach($case in $Cases){
    $interop=$route.StartsWith('interop')
    $path=Join-Path $output "$route-$case";$null=[IO.Directory]::CreateDirectory($path)
    if ($case -eq 'texture-stream-real') {
        if (!$StreamDds) { throw 'texture-stream-real requires -StreamDds (also accepts an sRGB or untagged PNG without DirectStorage)' }
        $assetExtension=[IO.Path]::GetExtension($StreamDds).ToLowerInvariant()
        if($assetExtension -notin '.dds','.png'){throw 'Use a DDS or PNG stream sample'}
        Copy-Item -LiteralPath $StreamDds -Destination (Join-Path $path "real$assetExtension")
        if ($StreamStorageRuntime) {
            if($assetExtension -ne '.dds'){throw 'DirectStorage requires a DDS stream sample'}
            if (!(Test-Path -LiteralPath "$StreamDds.f6ds")) { throw 'Pack the source DDS to a .f6ds sidecar first' }
            Copy-Item -LiteralPath "$StreamDds.f6ds" -Destination (Join-Path $path 'real.dds.f6ds')
            $runtimePath=Join-Path $path 'OptiScaler/DirectStorage'
            $null=[IO.Directory]::CreateDirectory($runtimePath)
            foreach($name in 'dstorage.dll','dstoragecore.dll'){ Copy-Item -LiteralPath (Join-Path $StreamStorageRuntime $name) -Destination $runtimePath }
        }
    }
    $caseDll=Join-Path $path 'OptiScaler.dll'
    if(!(Test-Path -LiteralPath $caseDll)){$null=New-Item -ItemType HardLink -Path $caseDll -Target $fixtureDll}
    if ($modAsiHash) {
        $caseAsi = Join-Path (Split-Path -Parent $caseDll) 'F6Mod.asi'
        Set-FixtureInput $modAsi $caseAsi
        if ((Get-FileHash -LiteralPath $caseAsi).Hash -ne $modAsiHash) { throw 'Test ASI hash mismatch' }
    }
    if((Get-FileHash -LiteralPath $caseDll).Hash -ne $hash){throw "Case artifact differs: $caseDll"}
    $gameExecutable=@{Genshin='YuanShen.exe';StarRail='StarRail.exe';ZZZ='ZenlessZoneZero.exe'}[$Game]
    $caseExe=Join-Path $path $gameExecutable;Copy-Item -LiteralPath $exe -Destination $caseExe
    $healthbarInputs=@()
    if ($case -eq 'srmi-backbuffer') {
        if ($Game -ne 'StarRail' -or !$SrmiSource) { throw 'srmi-backbuffer requires -Game StarRail and -SrmiSource (Robin package directory)' }
        $sourceIni = Get-Item -LiteralPath (Join-Path $SrmiSource 'Robin•Summeretto_SFW.ini')
        $body = [IO.File]::ReadAllText($sourceIni.FullName)
        $sections = foreach ($name in 'CustomShaderElement','ResourceUIButtonSelect','ResourceButtonPush') {
            $match = [regex]::Match($body, "(?ms)^\[$name\][^\[]*?(?=^\[|\z)")
            if (!$match.Success) { throw "Original package section missing: $name" }
            $match.Value
        }
        [IO.File]::WriteAllText((Join-Path $path 'source-sections.ini'), ($sections -join "`n"))
        $null = [IO.Directory]::CreateDirectory((Join-Path $path 'res'))
        Add-Type -AssemblyName System.Drawing
        foreach ($name in 'draw_2d.hlsl','Selected.png','Push.png') {
            $inputFile = Join-Path $SrmiSource "res/$name"
            $local = Join-Path $path "res/$name"
            Copy-Item -LiteralPath $inputFile -Destination $local
            $digest = (Get-FileHash -LiteralPath $inputFile).Hash
            if ((Get-FileHash -LiteralPath $local).Hash -ne $digest) { throw "Fixture copy differs: $name" }
            if ($route -eq $Routes[0]) { $modInputs += [pscustomobject]@{Path=$inputFile;SHA256=$digest} }
            if ($name -like '*.png') {
                $bitmap = [Drawing.Bitmap]::new($inputFile)
                try {
                    if ($bitmap.Width -ne 341 -or $bitmap.Height -ne 341) { throw 'Reference image size changed' }
                    $area = [Drawing.Rectangle]::new(0,0,341,341)
                    $data = $bitmap.LockBits($area, [Drawing.Imaging.ImageLockMode]::ReadOnly, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
                    try {
                        if ($data.Stride -ne 341*4) { throw 'Expected a tightly packed BGRA reference' }
                        $bytes = [byte[]]::new($data.Stride * $data.Height)
                        [Runtime.InteropServices.Marshal]::Copy($data.Scan0,$bytes,0,$bytes.Length)
                        [IO.File]::WriteAllBytes("$local.bgra",$bytes)
                    } finally { $bitmap.UnlockBits($data) }
                } finally { $bitmap.Dispose() }
            }
        }
        if ($route -eq $Routes[0]) { $modInputs += [pscustomobject]@{Path=$sourceIni.FullName;SHA256=(Get-FileHash -LiteralPath $sourceIni.FullName).Hash} }
    }
    if($case -eq 'healthbar'){
        $healthbarInputs=@(foreach($name in @('hp.ini','SummHp.CS.hlsl','OrderIds.CS.hlsl')){
            $source=Join-Path $HealthbarSource $name
            $target=Join-Path $path $name
            Copy-Item -LiteralPath $source -Destination $target
            $sourceHash=(Get-FileHash -LiteralPath $source).Hash
            if((Get-FileHash -LiteralPath $target).Hash -ne $sourceHash){throw "Healthbar input changed: $name"}
            [pscustomobject]@{Name=$name;SHA256=$sourceHash}
        })
    }
    if($case -eq 'taa'){
        if(!$DlssRuntime){throw 'taa requires a vendor DlssRuntime'}
        $vendor=(Get-Item -LiteralPath $DlssRuntime).FullName
        $targetVendor=Join-Path $path 'nvngx_dlss.dll'
        if(!(Test-Path -LiteralPath $targetVendor)){$null=New-Item -ItemType HardLink -Path $targetVendor -Target $vendor}
    }
    $miIni="$path/mi.ini"; $component='ShaderOverrideFixture'; $trigger='ps'; $hostRoot=''
    if ($case -eq 'srmi-mesh') {
        if ($Game -ne 'StarRail' -or !$SrmiSource) { throw 'srmi-mesh requires -Game StarRail and -SrmiSource' }
        $miIni="$path/Mods/Mesh/mesh.ini"; $component=''; $hostRoot="$path/fixture-host.ini"
        $null=[IO.Directory]::CreateDirectory((Split-Path -Parent $miIni))
        $packageRoot=(Get-Item -LiteralPath $SrmiSource).FullName
        $package=Join-Path $packageRoot 'Robin•Summeretto_SFW.ini'
        if ($UseFullSrmiPackage -and !(Test-Path -LiteralPath $package -PathType Leaf)) {
            $packageInis=@(Get-ChildItem -LiteralPath $packageRoot -Recurse -File -Filter 'Robin•Summeretto_SFW.ini')
            if ($packageInis.Count -ne 1) {throw 'Expected one Robin main INI below the selected package directory'}
            $package=$packageInis[0].FullName
        }
        $assetRoot=Split-Path -Parent $package
        $sourceText=[IO.File]::ReadAllText($package)
        $pieces=foreach ($part in 'HairA','FaceB','BodyA') {
            $mesh=$part.Substring(0,$part.Length-1)
            $sections=@("TextureOverrideRobin•Summeretto${mesh}IB","TextureOverrideRobin•Summeretto$part","ResourceRobin•Summeretto${part}IB",
                "TextureOverrideRobin•Summeretto${part}Diffuse","ResourceRobin•Summeretto${part}Diffuse")
            if ($part -eq 'FaceB') {$sections+='ResourceRobin•SummerettoFaceBDiffuse12','ResourceRobin•SummerettoFaceBDiffuse13'}
            if ($part -eq 'BodyA') {$sections+='TextureOverrideRobin•SummerettoBodyTexcoord','ResourceRobin•SummerettoBodyTexcoord'}
            foreach ($section in $sections) {
                $match=[regex]::Match($sourceText,"(?ms)^\[$section\][^\[]*?(?=^\[|\z)")
                if (!$match.Success) {throw "Original subdraw section not found: $section"}
                $match.Value
            }
            $assets=@("${mesh}Position.buf","$part.ib","${part}Diffuse.dds")
            if ($part -eq 'FaceB') {$assets+='FaceBDiffuse12.dds','FaceBDiffuse13.dds'}
            if ($part -eq 'BodyA') {$assets+='BodyTexcoord.buf'}
            foreach ($asset in $assets) {
                $source=Join-Path $assetRoot "Robin•Summeretto$asset"
                $ref=Join-Path $path "reference$asset"
                Copy-Item -LiteralPath $source -Destination $ref
                if ((Get-FileHash -LiteralPath $ref).Hash -ne (Get-FileHash -LiteralPath $source).Hash) {throw "Asset changed: $source"}
                if ($asset -notlike '*.buf' -or $asset -eq 'BodyTexcoord.buf') {Copy-Item -LiteralPath $source -Destination (Split-Path -Parent $miIni)}
                if ($route -eq $Routes[0]) {$modInputs += [pscustomobject]@{Path=$source;SHA256=(Get-FileHash -LiteralPath $source).Hash}}
            }
        }
        $presets=@([regex]::Matches($sourceText,'(?im)^global persist \$(FullSuit|Eyes)\s*=\s*\d+') | ForEach-Object Value)
        if ($presets.Count -ne 2) {throw 'Original body/face presets missing'}
        if ($UseFullSrmiPackage) {
            $miIni=$packageRoot
            $hostRoot=(Get-Item -LiteralPath $GimiHostRoot).FullName
            if ($route -eq $Routes[0]) {
                foreach ($file in @($hostRoot) + @((Get-ChildItem -LiteralPath $miIni -Filter '*.ini' -Recurse -File).FullName) +
                    @((Get-ChildItem -LiteralPath (Join-Path (Split-Path $hostRoot) 'SRMI') -Filter '*.ini' -Recurse -File).FullName)) {
                    $modInputs += [pscustomobject]@{Path=$file;SHA256=(Get-FileHash -LiteralPath $file).Hash}
                }
            }
        } else {
            [IO.File]::WriteAllText($miIni, ((@('[Constants]')+$presets+$pieces) -join "`n"))
            [IO.File]::WriteAllText($hostRoot,"[Include]`ninclude_recursive=Mods`n[ShaderRegexHost]`nshader_model=vs_5_0`nchecktextureoverride=ps-t0`nchecktextureoverride=ps-t1`nchecktextureoverride=vb1`nchecktextureoverride=ib`n")
        }
    }
    if ($case -eq 'cold-index-window') {
        $miIni="$path/Mods/ColdIndex/mi.ini"; $component=''; $hostRoot="$path/fixture-host.ini"
    }
    if ($case -eq 'package-unrelated-draw') {
        $miIni="$path/Mods/VisibilityFixture/mi.ini"; $component=''; $hostRoot="$path/fixture-host.ini"
        if ($BundledMiHost) { $miIni += "|$path/Mods/visibility-switch.ini" }
    }
    if ($case -in 'srmi-dispatch','srmi-dispatch-resize') {
        if ($Game -ne 'StarRail' -or !$GimiHostRoot) {throw 'srmi-dispatch requires the original SRMI host INI'}
        $miIni="$path/Mods/VisibilityFixture/mi.ini"; $component=''; $hostRoot="$path/fixture-host.ini"
        $shaderName=if($case -eq 'srmi-dispatch-resize'){'MultiSkinning4VG.hlsl'}else{'MultiSkinning1VG.hlsl'}
        $shader=Join-Path (Split-Path $GimiHostRoot) "SRMI/Shaders/$shaderName"
        $copy=Join-Path $path 'pose.hlsl'; Copy-Item -LiteralPath $shader -Destination $copy
        $sourceHash=(Get-FileHash -LiteralPath $shader).Hash
        if ((Get-FileHash -LiteralPath $copy).Hash -ne $sourceHash) {throw 'Copied compute shader differs from original'}
        if ($route -eq $Routes[0]) {$modInputs += [pscustomobject]@{Path=$shader;SHA256=$sourceHash}}
        if ($SrmiCaller) {
            $core=Join-Path (Split-Path $GimiHostRoot) 'SRMI'
            $null=[IO.Directory]::CreateDirectory("$path/Core/Shaders")
            Copy-Item -LiteralPath "$core/BatchedPose.ini" -Destination "$path/Core/BatchedPose.ini" -Force
            Get-ChildItem -LiteralPath "$core/Shaders" -Filter '*.hlsl' -File | Copy-Item -Destination "$path/Core/Shaders" -Force
            Copy-Item -LiteralPath $SrmiCaller -Destination "$path/caller.dxbc" -Force
            if ($route -eq $Routes[0]) {
                foreach ($file in $SrmiCaller,"$core/BatchedPose.ini") {
                    $modInputs += [pscustomobject]@{Path=$file;SHA256=(Get-FileHash -LiteralPath $file).Hash}
                }
            }
        }
    }
    if ($case -like 'vodyanitsa*') {
        $miIni=$VodyanitsaSource; $component="TextureOverride\$modNamespace\VodyanitsaFaceADiffuse"; $trigger='ps-t0'; $hostRoot=$GimiHostRoot
        if ($case -like 'vodyanitsa-package*') { $component='' }
        if ($case -eq 'vodyanitsa-package-skinning-gs-marker') { $hostRoot=$markerHost }
        if ($case -in @('vodyanitsa-creation-rebind','vodyanitsa-runtime-command-list','vodyanitsa-pipeline-recovery')) { $component="ps-t0@$component"; $trigger='ib' }
        $files=if ($case -eq 'vodyanitsa-package-outfit-model') {$modelFiles}
            elseif ($case -eq 'vodyanitsa-package-outfit-so-range') {($streamFiles+$outfitFiles) | Sort-Object -Unique}
            elseif ($case -like 'vodyanitsa-package-outfit-so-*') {$streamFiles}
            elseif ($case -like 'vodyanitsa-package-skinning*' -or $case -like 'vodyanitsa-package-writer-*') {$skinFiles}
            elseif ($case -like 'vodyanitsa-package-outfit*' -or $case -eq 'vodyanitsa-package-pair') {$outfitFiles} else {'VodyanitsaFaceADiffuse.dds'}
        foreach ($file in $files) {
            $source=Join-Path $VodyanitsaSource $file
            $target=Join-Path $path $(if($file -eq 'VodyanitsaFaceADiffuse.dds'){'expected-vodyanitsa.dds'}else{$file})
            Set-FixtureInput $source $target
            $expected=($modInputs | Where-Object Path -eq $source).SHA256
            if ((Get-FileHash -LiteralPath $target).Hash -ne $expected) { throw "Original package asset changed during fixture setup: $source" }
        }
        if ($case -eq 'vodyanitsa-package-pair') {
            $miIni="$VodyanitsaSource|$OdetteSource"
            foreach ($file in $odetteFiles) {
                $source=Join-Path $OdetteSource $file
                $target=Join-Path $path $file
                Copy-Item -LiteralPath $source -Destination $target
                if ((Get-FileHash -LiteralPath $target).Hash -ne ($modInputs | Where-Object Path -eq $source).SHA256) {
                    throw "Original package asset changed during fixture setup: $source"
                }
            }
        }
    }
    if ($case -eq 'srmi-coverage') {
        if ($Game -ne 'StarRail' -or !$SrmiSource) {throw 'srmi-coverage requires the Rocket SRMI package directory'}
        $miIni="$path/Mods/MaskFixture/mi.ini"; $component=''; $hostRoot="$path/fixture-host.ini"
        $maskSource=Join-Path $SrmiSource 'Robin_MaskTransparency.ini'
        $copy=Join-Path $path 'mask-source.ini'; Copy-Item -LiteralPath $maskSource -Destination $copy
        $sourceHash=(Get-FileHash -LiteralPath $maskSource).Hash
        if ((Get-FileHash -LiteralPath $copy).Hash -ne $sourceHash) {throw 'Copied mask rules differ from original'}
        if ($route -eq $Routes[0]) {$modInputs += [pscustomobject]@{Path=$maskSource;SHA256=$sourceHash}}
    }
    $modsRoot=if ($UseFullSrmiPackage) {$GimiModsRoot} elseif ($case -in 'cold-index-window','package-unrelated-draw','srmi-mesh','srmi-dispatch','srmi-dispatch-resize','srmi-coverage') {"$path/Mods"} elseif ($hostRoot) {$GimiModsRoot}
    if ($BundledMiHost) {
        $inputHost = Get-Item -LiteralPath $BundledMiHost
        $importer = @{Genshin='GIMI';StarRail='SRMI'}[$Game]
        $bundled = Join-Path $path "MiCore/$importer"
        $null = [IO.Directory]::CreateDirectory($bundled)
        Copy-Item -LiteralPath $inputHost.FullName -Destination "$bundled/d3dx.ini"
        Copy-Item -LiteralPath (Join-Path $inputHost.DirectoryName 'Core') -Destination $bundled -Recurse
        $modInputs += @(foreach ($coreFile in Get-ChildItem -LiteralPath $bundled -Recurse -File) {
            [pscustomobject]@{Path=$coreFile.FullName;SHA256=(Get-FileHash -LiteralPath $coreFile.FullName).Hash}
        })
    }
    if ($UseRememberedSelection -or $BundledMiHost) {
        $stateGame = @{Genshin='Genshin';StarRail='StarRail';ZZZ='ZZZ'}[$Game]
        $sidecarDir = Join-Path $path "fixture-local-data/HoYoShadeHub/F6/GIMI/$stateGame"
        $null = [IO.Directory]::CreateDirectory($sidecarDir)
        $savedHost = $hostRoot
        if ($UseStaleRememberedHost) {
            $savedHost = Join-Path $path 'old-fixture/d3dx.ini'
            $null = [IO.Directory]::CreateDirectory((Split-Path -Parent $savedHost))
            [IO.File]::WriteAllText($savedHost, "[Include]`ninclude_recursive = Mods`n[Loader]`ntarget = YuanShen.exe`n")
        }
        $saved = @"
[MI]
Version=1
Count=1
[Selection0]
Enabled=true
Ini=$miIni
Component=$component
Trigger=$trigger
HostRoot=$savedHost
ModsRoot=$modsRoot
$(if($BundledMiHost){"ScanRoot=$modsRoot`nLaunchSource=XXMI`nLaunchScanRoot=$modsRoot"})
Libraries=$(if($case -eq 'vodyanitsa-package-skinning-gs-marker'){Join-Path (Split-Path -Parent $markerHost) 'skin-marker.ini'})
"@
        [IO.File]::WriteAllText((Join-Path $sidecarDir 'selection-v1.ini'), $saved, [Text.UTF8Encoding]::new($false))
    }
    $ini=@"
[Upscalers]
Dx11Upscaler=$Backend
$(if($case -eq 'srmi-backbuffer'){"[Menu]`nDisableSplash=true`nF5LowHint=false`nShowFps=false"})
[GIMI]
Enabled=$(if($UseRememberedSelection -or $case -eq 'disabled' -or ($case -like 'texture-stream*' -and $case -ne 'texture-stream-mi')){'false'}else{'true'})
Ini=$(if(!$UseRememberedSelection){$miIni})
Component=$component
Trigger=$trigger
HostRoot=$hostRoot
ModsRoot=$modsRoot
Libraries=$(if($case -eq 'vodyanitsa-package-skinning-gs-marker'){Join-Path (Split-Path -Parent $markerHost) 'skin-marker.ini'})
$(if($BundledMiHost){"[F6MI]`nBundledCore=true`nSource=XXMI`nModsRoot=$modsRoot"})
$(if($case -like 'texture-stream*'){
    $packs=if($StreamMiniIni){$StreamMiniIni}elseif($case -eq 'texture-stream-order'){"$path/top.ini|$path/stream.ini"}elseif($case -eq 'texture-stream-reverse'){"$path/stream.ini|$path/top.ini"}else{"$path/stream.ini"}
    $directStorage=if($case -eq 'texture-stream-real' -and $StreamStorageRuntime){'true'}else{'false'}
    $textureEnabled=if($case -eq 'texture-stream-off'){'false'}else{'true'}
    "[MI Textures $Game]`nEnabled=$textureEnabled`nPacks=$packs`nDirectStorage=$directStorage"
})
[TAA]
Mode=$(if($case -eq 'taa'){'Replace'}else{'Discover'})
Profile=$(if($case -eq 'taa'){'taa-profile.ini'}else{'auto'})
[Libraries]
OptiDllPath=$path
NvngxDlssPath=$path
[FrameGen]
Enabled=false
External=false
FGInput=$(if($interop){'upscaler'}else{'nofg'})
FGOutput=$(if($interop){'dlssg'}else{'nofg'})
[DlssNr]
Enabled=false
NativeDepthFinder=true
[HoYoShade]
Enabled=false
[CAS]
Enabled=false
[OutputScaling]
Enabled=false
[Hotfix]
CheckForUpdate=false
[Plugins]
Path=$path/plugins
LoadAsiPlugins=false
[Spoofing]
DxgiFactoryWrapping=$(if($route -in @('wrapped','interop-wrapped')){'true'}else{'false'})
[Log]
LogToFile=true
LogToConsole=false
LogLevel=1
LogAsync=false
LogFileName=./OptiScaler.log
"@
    [IO.File]::WriteAllText((Join-Path $path 'OptiScaler.ini'),$ini,[Text.UTF8Encoding]::new($false))
    $caseArgs=@($case,$route)
    if ($CreationWindow) {$caseArgs+="create-$CreationWindow-capture"}
    if ($SrmiCaller) {$caseArgs+='captured'}
    if ($ProbeCreationOverlap) {$caseArgs+='creation-overlap'}
    if ($ProbeDispatchPreflight) {$caseArgs+='dispatch-preflight'}
    if ($ProbeDispatchMotion) {$caseArgs+='dispatch-motion'}
    if ($ProbeDispatchPressure) {$caseArgs+='dispatch-pressure'}
    if ($ProbeDispatchMaterialFallback) {
        $caseArgs+=if($DispatchMaterialContentionSucceeds){'dispatch-material-tracking'}else{'dispatch-material-fallback'}
    }
    if ($StreamMiniIni) {$caseArgs+='mini-package'}
    if ($BundledMiHost) {$caseArgs+='bundled-mi'}
    $process=Start-Process -FilePath $caseExe -ArgumentList $caseArgs -WorkingDirectory $path -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $path 'stdout.log') -RedirectStandardError (Join-Path $path 'stderr.log')
    $null=$process.Handle;$finished=$process.WaitForExit(45000)
    if(!$finished){$process.Kill();$process.WaitForExit()}
    $stdout=[IO.File]::ReadAllText((Join-Path $path 'stdout.log'))
    $caseHash=(Get-FileHash -LiteralPath $caseDll).Hash
    $logPath=Join-Path $path 'OptiScaler.log'
    $routeAndStartupVerified=$true
    if ($BundledMiHost) {
        $routeAndStartupVerified = $stdout.Contains('MI bundled source: source=XXMI core=') -and
            $stdout.Contains("MiCore/$importer/d3dx.ini")
    }
    $expectQuarantine=$case -in @('partial','parameters-partial','vodyanitsa-runtime-command-list')
    $quarantineVerified=$true
    $bindingLogVerified=$null
    $meshTraceVerified=$null
    $dispatchPreflightVerified=$null
    $dispatchMaterialFallbackVerified=$null
    if($interop -or $ProbeDispatchPreflight -or $ProbeDispatchMaterialFallback -or $case -in @('startup-command-list','binding-foreign','vodyanitsa-package-skinning-tbuffer','vodyanitsa-package-skinning-motion','vodyanitsa-package-skinning-existing-so','vodyanitsa-package-outfit-so-range') -or $case -like 'vodyanitsa-package-writer-*' -or $expectQuarantine) {
        $runtimeLog=if(Test-Path -LiteralPath $logPath){[IO.File]::ReadAllText($logPath)}else{''}
        if($interop){$routeAndStartupVerified=$runtimeLog.Contains('Created Dx11wDx12SC HWND')}
        $quarantineCount=[regex]::Matches($runtimeLog,'MI session quarantined:').Count
        if($case -eq 'startup-command-list') {
            $routeAndStartupVerified=$routeAndStartupVerified -and $quarantineCount -eq 0 -and
                $runtimeLog -match "MI session refused: pid=$($process.Id) generation=\d+ contextCovered=true creationCovered=true opaque=true exhausted=false firstLoss=ExecuteCommandList routeSlot=\d+"
        }
        if($expectQuarantine) {
            $counts=if($case -eq 'vodyanitsa-runtime-command-list'){'matched=0 executed=0'}else{'matched=[1-9]\d* executed=[1-9]\d*'}
            $quarantineVerified=$quarantineCount -eq 1 -and !$runtimeLog.Contains('MI session refused:') -and
                $runtimeLog -match "MI session quarantined: pid=$($process.Id) captureGeneration=[1-9]\d* sessionGeneration=[1-9]\d* routeSlot=\d+ firstLoss=ExecuteCommandList detectingThread=[1-9]\d* sessionThread=[1-9]\d* $counts(?!\d)"
        }
        if($case -eq 'binding-foreign') {
            $command,$expectedSlot='ps-t2=ref ResourceSavedAux unless_null','ps-t2 reason=command'
            $commandLine=(Select-String -LiteralPath (Join-Path $path 'mi.ini') -SimpleMatch $command).LineNumber
            $bindingLogVerified=[regex]::IsMatch($runtimeLog,"MI selected binding refused: pid=$($process.Id) [^\r\n]* indexed=true first=0 count=6 consumed=false [^\r\n]*phase=pre [^\r\n]*slot=$expectedSlot source=[^\r\n]*mi\.ini:${commandLine}(?!\d)")
        }
        if($case -eq 'vodyanitsa-package-skinning-existing-so') {
            $meshTraceVerified=$stdout.Contains('early SO: native descriptor and pixels unchanged; replacement range consumed; stale frame rejected') -and
                $runtimeLog -match 'MI mesh read:[^\r\n]*?upperbodyf commandProgram=[^\r\n]*issued=true [^\r\n]*sameFrame=true [^\r\n]*slot=0 stream=replacement result=submitted'
        }
        if($case -like 'vodyanitsa-package-writer-*') {
            $prefix="MI mesh read: pid=$($process.Id) [^\r\n]* frame=(\d+) draw=(\d+) rule=[^\r\n]*?upperbodyf commandProgram=[^\r\n]*? issued=(true|false) object=(\d+) rev=(\d+) bytes=(\d+):(\d+) published=0:(\d+) "
            $suffix='[^\r\n]* slot=0 stream=(?:replacement|original) result=(\S+) lastWriter=[^\r\n]*?upperbodyposition lastWriterFrame=\1 lastWriterDraw=(\d+) lastWriterRev=(\d+) '
            $reads=[regex]::Matches($runtimeLog,$prefix+$suffix)
            $meshTraceVerified=$false
            foreach ($short in $reads.Where({$_.Groups[9].Value -eq 'outside-write'})) {
                foreach ($inRange in $reads.Where({$_.Groups[9].Value -eq 'unproven-writer'})) {
                    $original=$reads.Where({$_.Groups[9].Value -eq 'submitted' -and $_.Groups[1].Value -eq $short.Groups[1].Value -and
                        $_.Groups[4].Value -eq $short.Groups[4].Value -and $_.Groups[5].Value -eq $short.Groups[11].Value -and
                        [uint64]$_.Groups[2].Value -lt [uint64]$short.Groups[2].Value})
                    if ($original.Count -gt 0 -and $short.Groups[1].Value -eq $inRange.Groups[1].Value -and $short.Groups[4].Value -eq $inRange.Groups[4].Value -and
                        $short.Groups[6].Value -eq $inRange.Groups[6].Value -and $short.Groups[7].Value -eq $inRange.Groups[7].Value -and
                        [uint64]$short.Groups[8].Value -lt [uint64]$short.Groups[7].Value -and [uint64]$inRange.Groups[8].Value -ge [uint64]$inRange.Groups[7].Value -and
                        [uint64]$short.Groups[5].Value -gt [uint64]$short.Groups[11].Value -and
                        [uint64]$inRange.Groups[5].Value -gt [uint64]$inRange.Groups[11].Value -and
                        [uint64]$inRange.Groups[11].Value -gt [uint64]$short.Groups[5].Value -and
                        [uint64]$inRange.Groups[10].Value -gt [uint64]$short.Groups[2].Value) {
                        $meshTraceVerified=$true
                    }
                }
            }
        }
        if($case -eq 'vodyanitsa-package-skinning-tbuffer') {
            $meshTraceVerified=$runtimeLog -match 'MI stream producer:[^\r\n]*stage=submitted [^\r\n]*rule=[^\r\n]*?upperbodyposition' -and
                $runtimeLog -match 'MI mesh read:[^\r\n]* frame=(?<frame>[1-9]\d*) [^\r\n]*rule=[^\r\n]*?upperbodyf commandProgram=[^\r\n]*issued=true [^\r\n]*writer=[^\r\n]*?upperbodyposition writerFrame=\k<frame> writerDraw=[1-9]\d* sameFrame=true' -and
                $runtimeLog -match 'MI mesh read:[^\r\n]* frame=(?<frame>[1-9]\d*) [^\r\n]*rule=[^\r\n]*?upperbodyf commandProgram=[^\r\n]*issued=true [^\r\n]*slot=2 stream=replacement result=submitted [^\r\n]*attemptFrame=\k<frame> attemptDraw=[1-9]\d* attemptStage=submitted' -and
                $runtimeLog -match 'MI mesh read:[^\r\n]*?upperbodyf commandProgram=[^\r\n]*issued=false [^\r\n]*slot=2 stream=original result=unproven-writer lastWriter=[^\r\n]*?upperbodyposition [^\r\n]*lastWriterRev=[1-9]\d*' -and
                $runtimeLog -match 'MI mesh read:[^\r\n]*?upperbodyf commandProgram=[^\r\n]*issued=false [^\r\n]*slot=2 stream=original result=outside-write lastWriter=[^\r\n]*?upperbodyposition' -and
                $runtimeLog -notmatch 'MI stream producer:[^\r\n]*reason=TBuffer used register range' -and
                $runtimeLog -match 'MI mesh bindings:[^\r\n]*upperbodyf [^\r\n]*ps\d+=resource[^\r\n]*?upperbodyfdiffuse'
        }
        if($case -eq 'vodyanitsa-package-skinning-motion') {
            $historyReads=[regex]::Matches($runtimeLog,'MI mesh read:[^\r\n]*?upperbodyf commandProgram=[^\r\n]*issued=true [^\r\n]*writerFrame=(?<pose>[1-9]\d*) writerDraw=[1-9]\d* sameFrame=false [^\r\n]*slot=2 stream=replacement result=submitted [^\r\n]*previousPose=true previousSource=(?<present>[1-9]\d*) refusal=none poseSource=\k<pose>(?!\d)')
            $meshTraceVerified=@($historyReads | Where-Object {$_.Groups['pose'].Value -eq $_.Groups['present'].Value}).Count -gt 0 -and
                @($historyReads | Where-Object {$_.Groups['pose'].Value -ne $_.Groups['present'].Value}).Count -gt 0 -and
                $runtimeLog -match 'MI mesh read:[^\r\n]*?upperbodyf commandProgram=[^\r\n]*issued=false [^\r\n]*slot=2 stream=original result=unproven-writer [^\r\n]*refusal=not-last-presented-position [^\r\n]*primaryObject=[1-9]\d* primaryRev=[1-9]\d* primaryBytes=\d+:[1-9]\d* primaryWriterFrame=[1-9]\d*'
        }
        if($case -eq 'vodyanitsa-package-outfit-so-range') {
            $meshTraceVerified=$runtimeLog -match 'MI mesh read:[^\r\n]*?upperbodyd commandProgram=[^\r\n]*issued=true [^\r\n]*indexFirst=44268 indexCount=21423 ' -and
                $runtimeLog -match 'MI mesh read:[^\r\n]*?upperbodyd commandProgram=[^\r\n]*issued=false [^\r\n]*indexFirst=44268 indexCount=21423 '
        }
        if($ProbeDispatchPreflight) {
            $dispatchPreflightVerified=$stdout.Contains('Dispatch clipped b0: same-frame replacement refused then recovered') -and
                $stdout.Contains('Dispatch b0: contended 256-byte window matched fresh pose pixels') -and
                $runtimeLog -match 'MI Dispatch pose refused: capture=[1-9]\d* session=[1-9]\d* frame=[1-9]\d* cs=1C932707D4D8DF41 [^\r\n]*reason=constant-window occurrences=1 callerUav=2 targetObject=[1-9]\d* b0Object=[1-9]\d* b0State=tracked b0First=16 b0Count=16 b0BufferBytes=320 b0ReadableBytes=64 b0TrustedBytes=64 callerBytes=96 requiredBytes=[1-9]\d* vertices=207504 pose=\d+ poseRange=\d+:\d+ callerGroups=1/1/1 groups=3243/1/1 threads=64'
        }
        if($ProbeDispatchMaterialFallback) {
            $refusalSlot,$refusalCase=if($DispatchMaterialContentionSucceeds){'ps-t5','ps-t5-bufferex'}else{'ps-t4','ps-t4-contended'}
            $refusalShape=if($DispatchMaterialContentionSucceeds){'dimension=1 srvDimension=11 srvFormat=39 ownerGeneration=[1-9]\d* object=[1-9]\d* view=0 mapped=false coverageUnknown=false'}
                else{'dimension=3 srvDimension=4 srvFormat=29 ownerGeneration=[1-9]\d* object=[1-9]\d* view=[1-9]\d* mapped=false coverageUnknown=true'}
            $dispatchMaterialFallbackVerified=$quarantineCount -eq 0 -and
                $runtimeLog -match "MI selected binding refused: pid=$($process.Id) [^\r\n]* indexed=true first=1 count=3 consumed=false [^\r\n]* slot=$refusalSlot reason=check-metadata-provider" -and
                $runtimeLog -match "MI shader resource check refused: pid=$($process.Id) [^\r\n]* slot=$refusalSlot $refusalShape"
            foreach($capacity in 969240,8300160) {
                $dispatchMaterialFallbackVerified=$dispatchMaterialFallbackVerified -and
                    $stdout -match "PASS Dispatch material fallback WARP nativeBytes=$capacity poseBytes=8300160 [^\r\n]* prepare=8/5 refusal=$refusalCase" -and
                    (!$DispatchMaterialContentionSucceeds -or $stdout.Contains("PASS Dispatch material contention WARP nativeBytes=$capacity slot=ps-t4 mode=private"))
            }
        }
    }
    $checkedFrames=if($case -in @('startup-command-list','vodyanitsa-runtime-command-list')){0}elseif($case -in @('partial','parameters-partial') -or $case -like 'vodyanitsa-package-skinning-default-*'){1}elseif($case -eq 'cold-index-window' -or $ProbeDispatchMaterialFallback){2}elseif($case -eq 'check-view-alias'){6}else{4}
    $passed=$routeAndStartupVerified -and $quarantineVerified -and $bindingLogVerified -ne $false -and $meshTraceVerified -ne $false -and $dispatchPreflightVerified -ne $false -and $dispatchMaterialFallbackVerified -ne $false -and $finished -and $process.ExitCode -eq 0 -and $caseHash -eq $hash -and
        $stdout.Contains("PASS MI raster mode=$case route=$route frames=$checkedFrames pid=$($process.Id)") -and $stdout.Contains("loaded=$caseDll")
    $results+=[pscustomobject]@{Game=$Game;Executable=$gameExecutable;Case=$case;Route=$route;RouteAndStartupVerified=$routeAndStartupVerified;QuarantineLogVerified=$(if($expectQuarantine){$quarantineVerified}else{$null});BindingLogVerified=$bindingLogVerified;MeshTraceVerified=$meshTraceVerified;DispatchPreflightVerified=$dispatchPreflightVerified;DispatchMaterialFallbackVerified=$dispatchMaterialFallbackVerified;Passed=$passed;CheckedFrames=$checkedFrames;Pid=$process.Id;ExitCode=$process.ExitCode;TimedOut=!$finished;Sha256=$caseHash;Directory=$path;HealthbarInputs=$healthbarInputs}
    Write-Output "$route/$case passed=$passed pid=$($process.Id) exit=$($process.ExitCode)"
}}
[pscustomobject]@{Utc=[DateTime]::UtcNow.ToString('O');Artifact=$dll;Sha256=$hash;ModAsiSha256=$modAsiHash;HostSha256=(Get-FileHash -LiteralPath $exe).Hash;
    RealGame=$false;UsesExplicitFactoryBarrier=$true;OwnNonactivatingOffscreenWindow=$true;ExecutesModCommands=$true;ProbeCreationOverlap=[bool]$ProbeCreationOverlap;ProbeDispatchPreflight=[bool]$ProbeDispatchPreflight;ProbeDispatchMaterialFallback=[bool]$ProbeDispatchMaterialFallback;DispatchMaterialContentionSucceeds=[bool]$DispatchMaterialContentionSucceeds;UseFullSrmiPackage=[bool]$UseFullSrmiPackage;UseStaleRememberedHost=[bool]$UseStaleRememberedHost;AuthenticModInputs=$modInputs;Cases=$results} |
    ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $output 'results.json') -Encoding utf8NoBOM
if(@($results|Where-Object{!$_.Passed}).Count){throw "MI raster controls failed; see $output/results.json"}
