#!/usr/bin/env bash
set -euo pipefail

# Builds PokemonLegendBlack2-iOS.ipa (arm64, No-JIT melonDS 1.0 Cached Interpreter + LBC1 Co-op Engine)
# Compatible with Sideloadly, AltStore, SideStore, TrollStore, and Feather.

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_CORE_DIR="${ROOT_DIR}/build-ios/core"
BUILD_XCODE_DIR="${ROOT_DIR}/build-ios/xcode"
DIST_DIR="${ROOT_DIR}/dist"

mkdir -p "${BUILD_CORE_DIR}" "${BUILD_XCODE_DIR}" "${DIST_DIR}"

echo "[1/5] Configuring & building melonDS 1.0 + legend_coop_core for iOS arm64 (No-JIT)..."
cmake -S "${ROOT_DIR}/core" -B "${BUILD_CORE_DIR}" \
  -G Ninja \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 \
  -DCMAKE_BUILD_TYPE=Release \
  -DLEGEND_CORE_ONLY=OFF

cmake --build "${BUILD_CORE_DIR}" --parallel

echo "[2/5] Merging static libraries into liblegend_merged.a..."
rm -f "${BUILD_CORE_DIR}/liblegend_merged.a"
STATIC_LIBS=()
while IFS= read -r lib; do
  STATIC_LIBS+=("${lib}")
done < <(find "${BUILD_CORE_DIR}" -name "*.a" ! -path "*/CMakeFiles/*" ! -name "liblegend_merged.a" | sort)

if [[ ${#STATIC_LIBS[@]} -eq 0 ]]; then
  echo "ERROR: No static libraries built in ${BUILD_CORE_DIR}" >&2
  exit 1
fi
printf '  + %s\n' "${STATIC_LIBS[@]}"
xcrun libtool -static -o "${BUILD_CORE_DIR}/liblegend_merged.a" "${STATIC_LIBS[@]}"

echo "[3/5] Generating Xcode project via XcodeGen..."
pushd "${ROOT_DIR}/ios" >/dev/null
xcodegen generate
popd >/dev/null

echo "[4/5] Compiling PokemonLegendBlack2.app for iphoneos arm64 (unsigned for sideload)..."
xcodebuild \
  -project "${ROOT_DIR}/ios/PokemonLegendBlack2.xcodeproj" \
  -scheme PokemonLegendBlack2 \
  -configuration Release \
  -sdk iphoneos \
  -destination "generic/platform=iOS" \
  -derivedDataPath "${BUILD_XCODE_DIR}" \
  CODE_SIGNING_ALLOWED=NO \
  CODE_SIGNING_REQUIRED=NO \
  CODE_SIGN_IDENTITY="" \
  build

APP_PATH="${BUILD_XCODE_DIR}/Build/Products/Release-iphoneos/PokemonLegendBlack2.app"
if [[ ! -f "${APP_PATH}/PokemonLegendBlack2" ]]; then
  echo "ERROR: Expected arm64 Mach-O binary not found at ${APP_PATH}/PokemonLegendBlack2" >&2
  exit 1
fi
file "${APP_PATH}/PokemonLegendBlack2"

echo "[5/5] Packaging unsigned IPA..."
PAYLOAD_DIR="${BUILD_XCODE_DIR}/Payload"
rm -rf "${PAYLOAD_DIR}"
mkdir -p "${PAYLOAD_DIR}"
cp -R "${APP_PATH}" "${PAYLOAD_DIR}/"

IPA_PATH="${DIST_DIR}/PokemonLegendBlack2-iOS.ipa"
rm -f "${IPA_PATH}"
pushd "${BUILD_XCODE_DIR}" >/dev/null
zip -qry "${IPA_PATH}" Payload
popd >/dev/null

echo "DONE: ${IPA_PATH}"
ls -lh "${IPA_PATH}"
unzip -l "${IPA_PATH}" | head -n 30
