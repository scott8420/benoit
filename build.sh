#!/usr/bin/env bash
# Benoit build. Fedora deps: gtkmm4.0-devel spdlog-devel libepoxy-devel cmake gcc-c++ (ninja-build optional).
# Builds build/benoit and build/benoit_selftest. Incremental; safe to re-run.
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"
gen=()
# Ninja only when configuring a fresh build dir -- never switch generators under an existing one.
if [ ! -f build/CMakeCache.txt ] && command -v ninja >/dev/null; then gen=(-G Ninja); fi
cmake -B build "${gen[@]}"
cmake --build build -j"$(nproc)"
echo ""
echo "Built: ./build/benoit  and  ./build/benoit_selftest"
echo "Smoke: ./build/benoit_selftest"
