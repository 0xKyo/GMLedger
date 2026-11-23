# Compila y corre los tests en Windows.
#   .\scripts\test.ps1                 # tests unitarios (Release)
#   .\scripts\test.ps1 -Ui             # + tests de interfaz (abren la ventana unos segundos)
#   .\scripts\test.ps1 -Config Debug   # configuración Debug (más lenta)
param(
  [ValidateSet('Debug', 'Release')][string]$Config = 'Release',
  [switch]$Ui
)
$ErrorActionPreference = 'Continue'  # los programas nativos escriben avisos a stderr; se juzga por el código de salida
Set-Location (Split-Path $PSScriptRoot -Parent)

$uiFlag = if ($Ui) { 'ON' } else { 'OFF' }
cmake --preset windows "-DCM_UI_TESTS=$uiFlag"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
cmake --build --preset "windows-$($Config.ToLower())"
if ($LASTEXITCODE) { exit $LASTEXITCODE }

$ctestArgs = @('--test-dir', 'build/windows', '-C', $Config, '--output-on-failure')
if (-not $Ui) { $ctestArgs += @('-L', 'unit') }
ctest @ctestArgs
exit $LASTEXITCODE
