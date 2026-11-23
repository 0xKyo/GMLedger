#!/usr/bin/env bash
# Compila y corre los tests en Linux (nativo).
#   ./scripts/test-linux.sh          # tests unitarios
#   ./scripts/test-linux.sh --ui     # + tests de interfaz (usa xvfb-run si no hay escritorio)
# Requisitos: ver README.md (GCC >= 13 o Clang >= 17, CMake, Ninja y las -dev de SDL3).
set -euo pipefail
cd "$(dirname "$0")/.."

UI=OFF
[ "${1:-}" = "--ui" ] && UI=ON

cmake --preset linux "-DCM_UI_TESTS=$UI"
cmake --build --preset linux-release

if [ "$UI" = ON ]; then
  RUN=""
  if [ -z "${DISPLAY:-}" ] && command -v xvfb-run >/dev/null 2>&1; then RUN="xvfb-run -a"; fi
  $RUN ctest --test-dir build/linux -C Release --output-on-failure
else
  ctest --test-dir build/linux -C Release --output-on-failure -L unit
fi
