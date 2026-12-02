param(
    [string]$GbarecompRoot = (Join-Path $PSScriptRoot '..\gbarecomp')
)
# Recompiles the freely licensed replacement BIOS (third_party/cultofgba_bios)
# into generated_bios_open/, which the default build links. Needs no file of
# yours. Run after building gba_recompile:
#   cmake -S gbarecomp -B gbarecomp\build ; cmake --build gbarecomp\build --config Release --target gba_recompile
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$engine = (Resolve-Path $GbarecompRoot).Path
$tool = @("$engine\build\Release\gba_recompile.exe", "$engine\build\gba_recompile.exe") |
    Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $tool) { throw "gba_recompile not found under $engine\build. Build it first." }

$bios = Join-Path $root 'third_party\cultofgba_bios'
& $tool --bios (Join-Path $bios 'bios.bin') --config (Join-Path $bios 'recompile.toml') `
    --out (Join-Path $root 'generated_bios_open')
exit $LASTEXITCODE
