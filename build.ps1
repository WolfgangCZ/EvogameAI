<#
.SYNOPSIS
    Build evo_sim with GCC (MinGW-w64), no Visual Studio needed.
.DESCRIPTION
    Configures CMake with Ninja (if installed) or "MinGW Makefiles", then builds.
    Release -> build\Release\evo_sim.exe, Debug -> build-debug\Debug\evo_sim.exe.
.EXAMPLE
    .\build.ps1              # Release build
    .\build.ps1 -Debug       # Debug build (asserts on, no optimization)
    .\build.ps1 -Clean       # wipe the build folder and rebuild from scratch
    .\build.ps1 -Run         # build, then start the window
    .\build.ps1 -Bench       # build, then run the headless benchmark
    .\build.ps1 -CMakeArgs '-DEVO_NATIVE=ON'   # extra configure options
#>
param(
    [switch]$Debug,
    [switch]$Clean,
    [switch]$Run,
    [switch]$Bench,
    [string[]]$CMakeArgs = @()
)
# No $ErrorActionPreference='Stop': in PowerShell 5.1 it makes any stderr line
# from cmake/gcc (even a warning) fatal. Failures are caught via $LASTEXITCODE.
Set-Location $PSScriptRoot

foreach ($tool in 'cmake', 'gcc', 'git') {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        Write-Host "'$tool' not found on PATH." -ForegroundColor Red
        if ($tool -eq 'gcc') {
            Write-Host 'Install GCC (MinGW-w64), then open a NEW terminal:'
            Write-Host '  winget install BrechtSanders.WinLibs.POSIX.UCRT'
        }
        exit 1
    }
}

$config = if ($Debug) { 'Debug' } else { 'Release' }
$dir    = if ($Debug) { 'build-debug' } else { 'build' }
$gen    = if (Get-Command ninja -ErrorAction SilentlyContinue) { 'Ninja' } else { 'MinGW Makefiles' }

# A build folder made by another generator (e.g. NMake / Visual Studio) can't be reused.
$cache = Join-Path $dir 'CMakeCache.txt'
if ((Test-Path $cache) -and -not (Select-String -Path $cache -SimpleMatch "CMAKE_GENERATOR:INTERNAL=$gen" -Quiet)) {
    Write-Host "Build folder '$dir' was configured with another generator; recreating it."
    $Clean = $true
}
if ($Clean -and (Test-Path $dir)) { Remove-Item -Recurse -Force $dir }

if (-not (Test-Path $cache)) {
    cmake -B $dir -G $gen "-DCMAKE_BUILD_TYPE=$config" -DCMAKE_C_COMPILER=gcc @CMakeArgs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
cmake --build $dir --parallel
if ($LASTEXITCODE) { exit $LASTEXITCODE }

$exe = Join-Path $dir "$config\evo_sim.exe"
Write-Host "Built $exe" -ForegroundColor Green
if ($Run)   { & $exe }
if ($Bench) { & $exe --bench }
