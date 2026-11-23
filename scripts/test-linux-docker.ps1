# Corre los tests en Linux (Ubuntu 24.04, GCC 13) dentro de Docker, desde Windows.
#   .\scripts\test-linux-docker.ps1          # tests unitarios
#   .\scripts\test-linux-docker.ps1 -Ui      # + tests de interfaz con xvfb (NO verificado todavía en Linux)
#   .\scripts\test-linux-docker.ps1 -Fresh   # descarta la caché de compilación
# Requiere Docker Desktop en ejecución. La primera vez descarga la imagen y compila las dependencias (~10 min);
# después reutiliza la caché (volumen 'cm_linux_work').
param([switch]$Ui, [switch]$Fresh)
$ErrorActionPreference = 'Continue'  # docker escribe progreso a stderr; se juzga por el código de salida
$tool = Split-Path $PSScriptRoot -Parent
$uiFlag = if ($Ui) { 'ON' } else { 'OFF' }

$script = @"
set -e
export DEBIAN_FRONTEND=noninteractive
if ! command -v cmake >/dev/null; then
  apt-get update -qq
  apt-get install -y -qq build-essential cmake ninja-build git pkg-config libgl1-mesa-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libasound2-dev libpulse-dev libudev-dev libdrm-dev libgbm-dev libegl1-mesa-dev libxtst-dev xvfb libgl1-mesa-dri > /dev/null 2>&1
fi
mkdir -p /work/src && cd /work
rm -rf /work/src/* && tar -C /src --exclude=build --exclude=.git -cf - . | tar -C /work/src -xf -
cd /work/src
cmake --preset linux -DCM_UI_TESTS=$uiFlag > /tmp/cfg.log 2>&1 || { tail -30 /tmp/cfg.log; exit 1; }
cmake --build --preset linux-release > /tmp/build.log 2>&1 || { grep -E "error:|undefined reference" /tmp/build.log | head -40; tail -5 /tmp/build.log; exit 1; }
if [ "$uiFlag" = ON ]; then
  xvfb-run -a ctest --test-dir build/linux -C Release --output-on-failure
else
  ctest --test-dir build/linux -C Release --output-on-failure -L unit
fi
"@
$file = Join-Path $env:TEMP 'cm_linux_tests.sh'
[IO.File]::WriteAllText($file, ($script -replace "`r`n", "`n"))

if ($Fresh) { docker volume rm cm_linux_work 2>$null | Out-Null }
docker volume create cm_linux_work | Out-Null
docker run --rm -v "${tool}:/src:ro" -v "cm_linux_work:/work" -v "${file}:/run-tests.sh:ro" ubuntu:24.04 bash /run-tests.sh
exit $LASTEXITCODE
