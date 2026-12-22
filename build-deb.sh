#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
if [[ $(dpkg --print-architecture) != amd64 ]]; then
  echo "AX Buddy's package target is amd64." >&2
  exit 1
fi
if ! grep -Eq '^VERSION_CODENAME=bookworm$' /etc/os-release && ! grep -Eq 'MX-23' /etc/mx-version 2>/dev/null; then
  echo "Build on Debian 12 (Bookworm) or MX 23.x to retain target compatibility." >&2
  exit 1
fi
for package in build-essential cmake qtbase5-dev libqt5serialport5-dev libarchive-dev libqt5sql5-sqlite dpkg-dev; do
  if ! dpkg-query -W -f='${Status}' "$package" 2>/dev/null | grep -qx 'install ok installed'; then
    echo "Missing build dependency: $package" >&2
    echo "Install dependencies with the command in README.md, then run this script again." >&2
    exit 1
  fi
done
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel
ctest --test-dir build --output-on-failure
(cd build && cpack -G DEB)
echo "Package created in $(pwd)/build"
