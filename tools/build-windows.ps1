param([string]$Configuration = 'Release')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
cmake -S $root -B (Join-Path $root 'out\build') -G 'Visual Studio 17 2022' -A x64
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed' }
cmake --build (Join-Path $root 'out\build') --config $Configuration
if ($LASTEXITCODE -ne 0) { throw 'Windows build failed' }
ctest --test-dir (Join-Path $root 'out\build') -C $Configuration --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
