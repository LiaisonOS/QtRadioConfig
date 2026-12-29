#!/usr/bin/env bash
# Build QtRadioConfig (Qt6). Author: Sylvain Deguire (VA2OPS)
set -e
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/../QtRadioConfig-build"
mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"
qmake6 "$SCRIPT_DIR/QtRadioConfig.pro"
make -j$(nproc)
echo "Binary: $BUILD_DIR/QtRadioConfig"
