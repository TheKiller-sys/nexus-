# Construye NEXUS Alpha en Windows (PowerShell).
# Uso: .\scripts\build.ps1 [-BuildType Release] [-Python]

param(
    [string]$BuildType = "Release",
    [switch]$Python
)

$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$BuildDir = Join-Path $Root "build"

Write-Host "== NEXUS build ($BuildType) =="
Write-Host "raiz: $Root"

if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    Write-Error "cmake no está instalado o no está en PATH"
    exit 1
}

$PythonFlag = if ($Python) { "ON" } else { "OFF" }

cmake -S $Root -B $BuildDir `
    -DCMAKE_BUILD_TYPE=$BuildType `
    -DNEXUS_BUILD_TESTS=ON `
    -DNEXUS_BUILD_PYTHON=$PythonFlag

if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

cmake --build $BuildDir --config $BuildType --parallel

if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host ""
Write-Host "== binarios =="
Get-ChildItem -Path $BuildDir -Recurse -Include "nexus_cli*", "nexus_tests*" -File |
    Select-Object -ExpandProperty FullName

Write-Host ""
Write-Host "Ejecuta los tests con: ctest --test-dir build --output-on-failure"
