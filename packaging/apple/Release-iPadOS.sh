#!/bin/bash
set -euo pipefail
source "$(dirname -- "$0")/release-common.sh"

mode=${1:-}
build_number=${2:-}
[[ $# -eq 2 && ($mode == smoke || $mode == release) && $build_number =~ ^[1-9][0-9]{0,3}$ ]] || die 'Usage: bash Release-iPadOS.sh smoke|release <positive build number, up to four digits>'
signing=(CODE_SIGNING_ALLOWED=NO)
if [[ $mode == release ]]; then
    : "${LC_APPLE_TEAM:?Set your Apple Developer team ID}"
    signing=("DEVELOPMENT_TEAM=$LC_APPLE_TEAM" CODE_SIGN_STYLE=Automatic -allowProvisioningUpdates)
fi

release_checkout ipados
assets=${LC_IPADOS_ASSETS:-}
if [[ -n $assets ]]; then
    [[ -f "$assets/AppIcon.appiconset/Contents.json" ]] || die 'The asset catalog must contain AppIcon.appiconset.'
    assets=$(cd -- "$assets" && pwd -P)
    if [[ $mode == release ]]; then
        [[ $assets == "$root/"* ]] || die 'Use an asset catalog from the tagged checkout.'
        git ls-files --error-unmatch "$assets/AppIcon.appiconset/Contents.json" >/dev/null
    fi
fi
xcodebuild -version -sdk iphoneos
cmake --preset ipados -DLOUDNESS_FORMATS='AUv3;Standalone' -DLOUDNESS_COPY_PLUGIN_AFTER_BUILD=OFF -DCMAKE_XCODE_GENERATE_SCHEME=ON \
    "-DLOUDNESS_IPADOS_BUILD_VERSION=$build_number" "-DLOUDNESS_IPADOS_ASSETS=$assets"
project="$run/cmake/ipados/LoudnessControl.xcodeproj"
schemes=$(xcodebuild -list -project "$project")
printf '%s\n' "$schemes"
scheme=$(printf '%s\n' "$schemes" | awk '/^[[:space:]]*Schemes:/ { found=1; next } found && /_Standalone[[:space:]]*$/ { sub(/^[[:space:]]+/, ""); sub(/[[:space:]]+$/, ""); print }')
[[ -n $scheme && $scheme != *$'\n'* ]] || die 'Could not identify one standalone scheme.'
pending="$run/pending/LoudnessControl.xcarchive"
mkdir -p "$run/pending"
xcodebuild archive -project "$project" -scheme "$scheme" -configuration Release \
    -destination 'generic/platform=iOS' -archivePath "$pending" "${signing[@]}"

app="$pending/Products/Applications/Loudness Control.app"
extensions=("$app"/PlugIns/*.appex)
[[ ${#extensions[@]} -eq 1 && -d ${extensions[0]} ]] || die 'Archive is missing its embedded AUv3 extension.'
[[ -f "$app/DistributionNotices/LoudnessControl-Notices.txt" ]] || die 'Archive is missing its distribution notices.'
app_id=com.JaimeShirazi.LoudnessControl
expected_id=$app_id
for bundle in "$app" "${extensions[0]}"; do
    plist="$bundle/Info.plist"
    value() { /usr/libexec/PlistBuddy -c "Print $1" "$plist"; }
    [[ $(value CFBundleIdentifier) == "$expected_id" && $(value CFBundleShortVersionString) == "$version" && $(value CFBundleVersion) == "$build_number" ]] || die "Archive ID or version mismatch: $bundle"
    [[ $(value UIDeviceFamily:0) == 2 ]] && ! value UIDeviceFamily:1 >/dev/null 2>&1 || die "Expected iPad-only device family: $bundle"
    [[ $(value MinimumOSVersion) == 16.0 ]] || die "Expected deployment target iOS 16.0: $bundle"
    [[ $(xcrun lipo -archs "$bundle/$(value CFBundleExecutable)") == arm64 ]] || die "Expected device arm64: $bundle"
    if [[ $mode == release ]]; then codesign --verify --strict --verbose=2 "$bundle"; fi
    expected_id="$app_id.LoudnessControlAUv3"
done
archive="$run/LoudnessControl-$version-$build_number-$mode.xcarchive"
mv "$pending" "$archive"
printf 'Archive: %s\n' "$archive"
