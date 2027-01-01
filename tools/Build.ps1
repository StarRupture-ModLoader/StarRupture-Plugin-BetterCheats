<#
.SYNOPSIS
  Builds BetterCheats in one of three modes and runs the unit tests.

.DESCRIPTION
  All three modes build the "Client Release" configuration of the solution, the one the
  release workflow and the local update script build, and write the DLL to
  build\Client Release\Plugins\BetterCheats.dll.

  Dev      Incremental build with parallel compile. Unit tests run only when the code they
           cover changed since the last passing run.
  Strict   Clean rebuild with Level4 warnings on this plugin's own files (the SDK sources,
           the SDK headers and the vendored json headers stay quiet). While $strictEnforced
           is off the warnings are only reported: the count and the most frequent kinds
           print at the end and the build does not fail. Turn it on to fail the build on any
           warning. Unit tests run.
  Release  Clean rebuild of the same solution and configuration release.yml builds, then the
           unit tests always. It runs tools\check-source.ps1 and tools\format-check.ps1 first
           (both report only until their $enforced switch is on). It fails on a failing test,
           on a -dev version label, and on a PLUGINCL004 warning.

  Every mode stamps the version with /p:ModLoaderBuildTag=<Version>, prints the Rule3
  member-read summary the MSBuild build produces, and verifies the version string is inside
  the DLL. The first output line names the mode.

  The unit tests are tests\BetterCheatsTests.vcxproj (not part of the solution build); the
  exe lands in build\tests\bettercheats_tests.exe and its exit code decides pass or fail.

.PARAMETER Mode
  Dev, Strict or Release.

.PARAMETER Version
  The label stamped into the DLL. Default 0.0.0-dev.0. Release refuses a label containing
  "-dev": pass the release label.

.PARAMETER GameSdkRoot
  Game SDK checkout (/p:GameSDKRoot). Default: what Shared.props finds.

.PARAMETER PluginSdkRoot
  Plugin SDK checkout root; its include folder is passed as /p:PluginSDKInclude.
  Default: what Shared.props finds (the sibling StarRupture-Plugin-SDK folder).

.PARAMETER ClangFormat
  Path to clang-format.exe for the format check (Release). Default: the one on PATH.

.PARAMETER SkipTests
  Skip the unit tests.

.EXAMPLE
  tools\Build.ps1 -Mode Dev
.EXAMPLE
  tools\Build.ps1 -Mode Strict -Version 0.27.0-dev.1
.EXAMPLE
  tools\Build.ps1 -Mode Release -Version 0.27.0
#>
param(
    [Parameter(Mandatory = $true)][ValidateSet('Dev', 'Strict', 'Release')][string]$Mode,
    [string]$Version = '0.0.0-dev.0',
    [string]$GameSdkRoot,
    [string]$PluginSdkRoot,
    [string]$ClangFormat,
    [switch]$SkipTests
)
$ErrorActionPreference = 'Stop'
# Strict fails the build on any warning in this plugin's own files. Set $strictEnforced to $false to
# only report them (the count and the most frequent kinds still print).
$strictEnforced = $true

$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo
$clock = [System.Diagnostics.Stopwatch]::StartNew()

if ($Mode -eq 'Release' -and $Version -match '-dev') {
    Write-Host "refused: Release mode will not stamp the dev label '$Version'. Pass -Version <release label>."
    exit 1
}

if ($Mode -eq 'Release') {
    Write-Host '--- Hygiene'
    & (Join-Path $PSScriptRoot 'check-source.ps1')
    if ($LASTEXITCODE -ne 0) { Write-Host 'FAIL: hygiene check found problems'; exit 1 }

    Write-Host '--- Format'
    & (Join-Path $PSScriptRoot 'format-check.ps1') -ClangFormat $ClangFormat
    if ($LASTEXITCODE -ne 0) { Write-Host 'FAIL: format check found problems'; exit 1 }
}

$msbuild = (Get-Command msbuild -ErrorAction SilentlyContinue).Source
if (-not $msbuild) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
}
if (-not $msbuild) { Write-Host 'refused: msbuild not found'; exit 1 }

# One MSBuild /p: argument with the quotes around just the value, so a path with a space
# stays one argument (the way the release workflow and the update script pass them). A
# trailing run of backslashes is doubled so it cannot escape the closing quote.
function Format-MsBuildProp {
    param([string]$Name, [string]$Value)
    $Value = $Value -replace '(\\+)$', '$1$1'
    return '/p:{0}="{1}"' -f $Name, $Value
}

$props = @(
    (Format-MsBuildProp 'Configuration' 'Client Release'),
    '/p:Platform=x64',
    '/p:PostBuildEventUseInBuild=false',
    (Format-MsBuildProp 'ModLoaderBuildTag' $Version),
    '/p:CL_MP=true', '/m', '/nodeReuse:false', '/v:minimal'
)
if ($GameSdkRoot) { $props += (Format-MsBuildProp 'GameSDKRoot' $GameSdkRoot) }
if ($PluginSdkRoot) {
    $root = $PluginSdkRoot.TrimEnd('\', '/')
    $props += (Format-MsBuildProp 'PluginSDKInclude' "$root\include")
    $props += (Format-MsBuildProp 'StarRupturePluginSDKRoot' "$root\")
}
if ($Mode -eq 'Strict') { $props += $(if ($strictEnforced) { '/p:BetterCheatsStrict=1' } else { '/p:BetterCheatsStrict=report' }) }
$target = if ($Mode -eq 'Dev') { 'Build' } else { 'Rebuild' }

Write-Host "MODE=$Mode VERSION=$Version TARGET=$target STRICT_ENFORCED=$strictEnforced"

$logDir = Join-Path $repo 'build\logs'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$buildLog = Join-Path $logDir "build-$Mode.log"
# A native command's stderr must not turn into a terminating error.
$ErrorActionPreference = 'Continue'
& $msbuild StarRupture-Plugin-BetterCheats.sln "/t:$target" @props 2>&1 | Tee-Object -FilePath $buildLog
$buildExit = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
if ($buildExit -ne 0) { Write-Host 'BUILDFAIL'; exit 1 }

Write-Host '--- Rule3'
$rule3 = Select-String -Path $buildLog -Pattern 'finding\(s\)' | Select-Object -Last 1
if ($rule3) { Write-Host $rule3.Line } else { Write-Host 'Rule3: no summary line found in the build output'; if ($Mode -eq 'Release') { exit 1 } }
if ($Mode -eq 'Release' -and (Select-String -Path $buildLog -Pattern 'PLUGINCL004' -Quiet)) {
    Write-Host 'FAIL: PLUGINCL004 in the build output'; exit 1
}

if ($Mode -eq 'Strict') {
    Write-Host '--- Strict warnings'
    $warnings = @(Select-String -Path $buildLog -Pattern 'warning C\d+' | ForEach-Object { $_.Line.Trim() } | Sort-Object -Unique)
    Write-Host ("strict: {0} warning(s)" -f $warnings.Count)
    $warnings | ForEach-Object { if ($_ -match 'warning (C\d+)') { $Matches[1] } } | Group-Object | Sort-Object Count -Descending |
        Select-Object -First 10 | ForEach-Object { Write-Host ("  {0}  {1}" -f $_.Name, $_.Count) }
    if ($warnings.Count -gt 0 -and -not $strictEnforced) { Write-Host '(report only)' }
}

$dll = Join-Path $repo 'build\Client Release\Plugins\BetterCheats.dll'
$text = [System.Text.Encoding]::GetEncoding('iso-8859-1').GetString([System.IO.File]::ReadAllBytes($dll))
if ($text.IndexOf($Version, [System.StringComparison]::Ordinal) -lt 0) { Write-Host "FAIL: '$Version' is not in $dll"; exit 1 }
Write-Host "DLL: $dll"
Write-Host "DLL version string '$Version': present"
Write-Host "DLL md5: $((Get-FileHash -LiteralPath $dll -Algorithm MD5).Hash)"

if (-not $SkipTests) {
    # Dev skips the tests when nothing they cover changed since the last pass.
    $covered = @('BetterCheats\building_ids.h', 'modules\common\cdo_retry.h', 'modules\common\live_scan.h', 'modules\common\worst_frame.h', 'modules\common\sliced_scan.h','modules\common\active_profile.h', 'modules\common\session_store.h', 'modules\common\session_store.cpp', 'BetterCheats\server_protocol.h',
        'modules\common\module.h', 'modules\common\module_host.h', 'modules\best_movement\movement_import.h', 'modules\best_movement\movement_import.cpp', 'modules\best_weapons\weapons_import.h', 'modules\best_weapons\weapons_import.cpp', 'modules\common\import_files.h', 'BetterCheats\plugin_config.h', 'BetterCheats\plugin_config.cpp')
    $covered += Get-ChildItem -Path (Join-Path $repo 'tests\*') -Include '*.cpp', '*.h', '*.vcxproj' -File |
        Sort-Object Name | ForEach-Object { "tests\$($_.Name)" }
    $sha = [System.Security.Cryptography.SHA1]::Create()
    $all = ($covered | ForEach-Object { (Get-FileHash -LiteralPath (Join-Path $repo $_) -Algorithm SHA1).Hash }) -join ''
    $hash = [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::ASCII.GetBytes($all)))
    $stampFile = Join-Path $repo 'build\tests\.last-pass'
    $exe = Join-Path $repo 'build\tests\bettercheats_tests.exe'
    if ($Mode -eq 'Dev' -and (Test-Path $stampFile) -and (Test-Path $exe) -and ((Get-Content $stampFile -Raw).Trim() -eq $hash)) {
        Write-Host '--- Tests: skipped (the code they cover is unchanged since the last pass)'
    } else {
        Write-Host '--- Tests'
        $testLog = Join-Path $logDir "tests-$Mode.log"
        $ErrorActionPreference = 'Continue'
        $testProps = @('/p:Configuration=Release', '/p:Platform=x64', '/m', '/nodeReuse:false', '/v:minimal')
        if ($PluginSdkRoot) { $testProps += (Format-MsBuildProp 'PluginSDKInclude' ($PluginSdkRoot.TrimEnd('\', '/') + '\include')) }
        & $msbuild tests\BetterCheatsTests.vcxproj @testProps 2>&1 | Tee-Object -FilePath $testLog
        $testBuildExit = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
        if ($testBuildExit -ne 0) { Write-Host 'TESTBUILDFAIL'; exit 1 }
        & $exe
        $code = $LASTEXITCODE
        Write-Host "TESTS EXIT=$code"
        if ($code -ne 0) { exit 1 }
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $stampFile) | Out-Null
        Set-Content -LiteralPath $stampFile -Value $hash
    }
}

$clock.Stop()
Write-Host ("EXIT=0 MODE={0} elapsed {1:N1}s" -f $Mode, $clock.Elapsed.TotalSeconds)
exit 0
