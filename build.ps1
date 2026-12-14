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
    .\build.ps1 -Gcc C:\msys64\ucrt64\bin\gcc.exe   # use this compiler
.NOTES
    The compiler is the first 64-bit GCC >= 8 found: -Gcc, then every gcc on
    PATH, then the usual install folders (MSYS2, WinLibs via winget, C:\mingw64).
    Old 32-bit MinGW.org (C:\MinGW, GCC 6) is skipped: it can't build raylib
    and has no OpenMP.
#>
param(
    [switch]$Debug,
    [switch]$Clean,
    [switch]$Run,
    [switch]$Bench,
    [string[]]$CMakeArgs = @(),
    [string]$Gcc = ''
)
# No $ErrorActionPreference='Stop': in PowerShell 5.1 it makes any stderr line
# from cmake/gcc (even a warning) fatal. Failures are caught via $LASTEXITCODE.
Set-Location $PSScriptRoot

foreach ($tool in 'cmake', 'git') {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        Write-Host "'$tool' not found on PATH." -ForegroundColor Red
        exit 1
    }
}

# True for a 64-bit GCC 8 or newer (raylib needs MinGW-w64 headers; OpenMP needs libgomp)
function Test-Gcc([string]$path) {
    if (-not $path -or -not (Test-Path $path)) { return $false }
    $machine = (& $path -dumpmachine 2>$null | Out-String).Trim()
    $version = (& $path -dumpversion 2>$null | Out-String).Trim()
    $major = 0
    [void][int]::TryParse(($version -split '\.')[0], [ref]$major)
    return ($machine -like 'x86_64*') -and ($major -ge 8)
}

$candidates = @()
if ($Gcc) {
    if (Test-Gcc $Gcc) { $candidates += $Gcc }
    else { Write-Host "-Gcc $Gcc is not a 64-bit GCC >= 8; searching for another." -ForegroundColor Yellow }
}
$candidates += @(Get-Command gcc -All -ErrorAction SilentlyContinue | ForEach-Object { $_.Source })
$candidates += 'C:\msys64\ucrt64\bin\gcc.exe', 'C:\msys64\mingw64\bin\gcc.exe', 'C:\mingw64\bin\gcc.exe'
$candidates += @(Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs*\mingw64\bin\gcc.exe" -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
$gccPath = $candidates | Where-Object { Test-Gcc $_ } | Select-Object -First 1
if (-not $gccPath) {
    Write-Host 'No 64-bit GCC >= 8 found (checked PATH, MSYS2, WinLibs, C:\mingw64).' -ForegroundColor Red
    if (Get-Command gcc -ErrorAction SilentlyContinue) {
        Write-Host "The gcc on PATH ($((Get-Command gcc).Source)) is too old or 32-bit."
    }
    Write-Host 'Install GCC (MinGW-w64), then open a NEW terminal:'
    Write-Host '  winget install BrechtSanders.WinLibs.POSIX.UCRT'
    Write-Host 'or pass one explicitly: .\build.ps1 -Gcc C:\path\to\gcc.exe'
    exit 1
}
$gccPath = (Resolve-Path $gccPath).Path
# Its folder first on PATH: the matching make, libgomp and runtime DLLs are used
$env:Path = (Split-Path $gccPath) + ';' + $env:Path
Write-Host "Using $gccPath (GCC $((& $gccPath -dumpversion | Out-String).Trim()))"

$config = if ($Debug) { 'Debug' } else { 'Release' }
$dir    = if ($Debug) { 'build-debug' } else { 'build' }
$gen    = if (Get-Command ninja -ErrorAction SilentlyContinue) { 'Ninja' } else { 'MinGW Makefiles' }

# A build folder made by another generator (e.g. NMake / Visual Studio) can't be reused.
$cache = Join-Path $dir 'CMakeCache.txt'
if ((Test-Path $cache) -and -not (Select-String -Path $cache -SimpleMatch "CMAKE_GENERATOR:INTERNAL=$gen" -Quiet)) {
    Write-Host "Build folder '$dir' was configured with another generator; recreating it."
    $Clean = $true
}
# ...and neither can one made with another compiler
if ((Test-Path $cache) -and -not $Clean) {
    $line = Select-String -Path $cache -Pattern '^CMAKE_C_COMPILER:\w+=(.*)$' | Select-Object -First 1
    $cached = if ($line) { $line.Matches[0].Groups[1].Value } else { '' }
    if (-not $cached -or (($cached -replace '/', '\') -ne $gccPath)) {
        Write-Host "Build folder '$dir' was configured with another compiler ($cached); recreating it."
        $Clean = $true
    }
}
if ($Clean -and (Test-Path $dir)) { Remove-Item -Recurse -Force $dir }

if (-not (Test-Path $cache)) {
    cmake -B $dir -G $gen "-DCMAKE_BUILD_TYPE=$config" "-DCMAKE_C_COMPILER=$gccPath" @CMakeArgs
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
cmake --build $dir --parallel
if ($LASTEXITCODE) { exit $LASTEXITCODE }

$exe = Join-Path $dir "$config\evo_sim.exe"
Write-Host "Built $exe" -ForegroundColor Green
if ($Run)   { & $exe }
if ($Bench) { & $exe --bench }
