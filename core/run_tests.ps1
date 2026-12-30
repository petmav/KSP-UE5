<#
.SYNOPSIS
  One command: configure, build and test kspcore (unit tests + golden gate against harness\golden).

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File C:\Projects\KSP-UE5\core\run_tests.ps1
  powershell -NoProfile -ExecutionPolicy Bypass -File C:\Projects\KSP-UE5\core\run_tests.ps1 -Preset debug
  powershell -NoProfile -ExecutionPolicy Bypass -File C:\Projects\KSP-UE5\core\run_tests.ps1 -Fresh -TestFilter golden

.NOTES
  Toolchain: MSVC from Visual Studio 2022 Community (located with vswhere), CMake and Ninja bundled with Visual Studio
  (Common7\IDE\CommonExtensions\Microsoft\CMake\{CMake\bin,Ninja}). Falls back to cmake/ninja on PATH.
#>
param(
    [ValidateSet('relwithdebinfo', 'debug')] [string] $Preset = 'relwithdebinfo',
    [switch] $Fresh,
    [string] $TestFilter = '',
    [switch] $BuildOnly,
    # CI mode: skip the developer-only executables (wp12_height_oracle, wp12_bench: no ctest test uses them) and, when ccache
    # is on PATH, use it as the compiler launcher (the PCH switches itself off then, see KSPCORE_PCH) and print its stats.
    [switch] $Ci,
    # CI split over several runners (tools/ci/win_split.py, README "CI speed (Windows)"). "K/N":
    # -CompilePart compiles every N-th object file, to fill the compiler cache, and stops (nothing is linked or tested).
    [string] $CompilePart = '',
    # -TestPart builds everything and runs the K-th of N parts of the ctest list; writes ctest-K.json (all registered
    # tests) and junit-K.xml (the results) to build\<preset dir>\ci-results for the completeness check.
    [string] $TestPart = ''
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot

# ---- locate Visual Studio 2022 (Community first, then any edition). A newer Visual Studio next to it must not win: it does not carry
# the pinned 14.44 toolset (-Ci then fails, and without -Ci the build silently uses another compiler). It is the last resort only.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found at $vswhere" }
$vs = $null
foreach ($query in @(@('Microsoft.VisualStudio.Product.Community', '[17.0,18.0)'), @('*', '[17.0,18.0)'), @('*', '[18.0,19.0)'))) {
    if ($vs) { break }
    $vs = & $vswhere -products $query[0] -version $query[1] -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
}
if (-not $vs) { throw 'No Visual Studio 2022 installation with the x64 C++ tools found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

# ---- import the x64 developer environment (cl.exe, link.exe, INCLUDE, LIB) into this process
# CI pins the toolset to the development machine's (README "Toolchain on this machine"): the runner image's default moves
# without notice, and with MSVC 14.52.37025 the Jolt ground contacts are lost (README "CI speed (Windows)").
$vcvarsArgs = ''
if ($Ci) { $vcvarsArgs = ' -vcvars_ver=14.44' }
$envDump = & cmd.exe /s /c "`"$vcvars`"$vcvarsArgs >nul 2>&1 && set"
if ($LASTEXITCODE -ne 0) { throw "vcvars64.bat$vcvarsArgs failed ($LASTEXITCODE): is that toolset installed in $vs?" }
foreach ($line in $envDump) {
    $i = $line.IndexOf('=')
    if ($i -gt 0) { [Environment]::SetEnvironmentVariable($line.Substring(0, $i), $line.Substring($i + 1), 'Process') }
}

# ---- CMake / Ninja: Visual Studio's bundled copies first, PATH second
$vsCMakeDir = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake'
$cmake = Join-Path $vsCMakeDir 'CMake\bin\cmake.exe'
$ctest = Join-Path $vsCMakeDir 'CMake\bin\ctest.exe'
$ninjaDir = Join-Path $vsCMakeDir 'Ninja'
if (-not (Test-Path $cmake)) { $cmake = (Get-Command cmake).Source; $ctest = (Get-Command ctest).Source }
if (Test-Path (Join-Path $ninjaDir 'ninja.exe')) { $env:PATH = "$ninjaDir;$env:PATH" }

Write-Host "VS:     $vs"
Write-Host "cl:     $((Get-Command cl.exe).Source)"
Write-Host "cmake:  $cmake ($((& $cmake --version | Select-Object -First 1)))"
Write-Host "ninja:  $((Get-Command ninja.exe).Source)"

$ccache = $null
if ($Ci) {
    $ccache = Get-Command ccache -ErrorAction SilentlyContinue
    if ($ccache) {
        if (-not $env:CMAKE_C_COMPILER_LAUNCHER)   { $env:CMAKE_C_COMPILER_LAUNCHER   = 'ccache' }
        if (-not $env:CMAKE_CXX_COMPILER_LAUNCHER) { $env:CMAKE_CXX_COMPILER_LAUNCHER = 'ccache' }
        Write-Host "ccache: $($ccache.Source)"
    }
}

Push-Location $root
# one heavy run at a time on a development PC, with less memory and fewer threads (tools\heavy_run.ps1)
if (-not $Ci) { . (Join-Path $root 'tools\heavy_run.ps1'); Enter-HeavyRun "core run_tests $(Split-Path -Leaf (Split-Path -Parent $root)) $TestFilter" }
try {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $cfgArgs = @('--preset', $Preset)
    if ($Fresh) { $cfgArgs += '--fresh' }
    if ($Ci) { $cfgArgs += '-DKSPCORE_BUILD_DEV_TOOLS=OFF' }
    & $cmake @cfgArgs
    if ($LASTEXITCODE -ne 0) { throw "configure failed ($LASTEXITCODE)" }
    $tCfg = $sw.Elapsed.TotalSeconds
    $buildDir = Join-Path $root ('build\' + @{ relwithdebinfo = 'RelWithDebInfo'; debug = 'Debug' }[$Preset])

    if ($CompilePart) {
        $k, $n = $CompilePart.Split('/')
        $targets = Join-Path $buildDir 'ci-targets.txt'
        & ninja -C $buildDir -t targets all | Set-Content -Encoding ascii $targets
        if ($LASTEXITCODE -ne 0) { throw "ninja -t targets failed ($LASTEXITCODE)" }
        $objects = @(& python -I (Join-Path $root 'tools\ci\win_split.py') objects $k $n $targets)
        if ($LASTEXITCODE -ne 0) { throw "splitting the object list failed ($LASTEXITCODE)" }
        # in groups: the Windows command line takes 32k characters
        for ($i = 0; $i -lt $objects.Count; $i += 120) {
            $group = $objects[$i..([Math]::Min($i + 119, $objects.Count - 1))]
            & ninja -C $buildDir @group
            if ($LASTEXITCODE -ne 0) { throw "compile failed ($LASTEXITCODE)" }
        }
        if ($ccache) { & ccache -s }
        Write-Host ("configure {0:N1}s, compile {1:N1}s ({2} objects)" -f $tCfg, ($sw.Elapsed.TotalSeconds - $tCfg), $objects.Count)
        return
    }

    & $cmake --build --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
    $tBuild = $sw.Elapsed.TotalSeconds - $tCfg
    if ($ccache) { & ccache -s }
    if ($BuildOnly) { Write-Host ("configure {0:N1}s, build {1:N1}s" -f $tCfg, $tBuild); return }

    $testArgs = @('--preset', $Preset)
    if ($TestFilter) { $testArgs += @('-R', $TestFilter) }
    if ($TestPart) {
        $k, $n = $TestPart.Split('/')
        $results = Join-Path $buildDir 'ci-results'
        New-Item -ItemType Directory -Force $results | Out-Null
        $listing = Join-Path $results "ctest-$k.json"
        $names = Join-Path $buildDir 'ci-test-names.txt'
        & $ctest --preset $Preset --show-only=json-v1 | Set-Content -Encoding utf8 $listing
        if ($LASTEXITCODE -ne 0) { throw "ctest --show-only failed ($LASTEXITCODE)" }
        & python -I (Join-Path $root 'tools\ci\win_split.py') tests $k $n $listing $names
        if ($LASTEXITCODE -ne 0) { throw "splitting the test list failed ($LASTEXITCODE)" }
        $testArgs += @('--tests-from-file', $names, '--output-junit', (Join-Path $results "junit-$k.xml"))
    }
    $testArgs += @('-j', $(if ($env:CTEST_PARALLEL_LEVEL) { $env:CTEST_PARALLEL_LEVEL } else { [string]([Math]::Max(2, [int]$env:NUMBER_OF_PROCESSORS)) }))
    & $ctest @testArgs
    $rc = $LASTEXITCODE
    $tTest = $sw.Elapsed.TotalSeconds - $tCfg - $tBuild
    Write-Host ("configure {0:N1}s, build {1:N1}s, test {2:N1}s" -f $tCfg, $tBuild, $tTest)
    if ($rc -ne 0) { throw "tests failed ($rc)" }
    Write-Host 'ALL TESTS PASSED'
}
finally { if (-not $Ci) { Exit-HeavyRun }; Pop-Location }
