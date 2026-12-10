#!/bin/bash
set -euo pipefail
source "$(dirname -- "$0")/release-common.sh"

mode=${1:-}
[[ $mode == smoke || $mode == release ]] || die 'Usage: bash Release-macOS.sh smoke|release [--without-aax]'
shift
[[ $# -eq 0 || ($# -eq 1 && $1 == --without-aax) ]] || die 'Unknown macOS release argument.'
with_aax=false
if [[ $mode == release ]]; then
    : "${LC_MAC_APPLICATION_ID:?Set the Developer ID Application identity}"
    : "${LC_MAC_INSTALLER_ID:?Set the Developer ID Installer identity}"
    : "${LC_MAC_NOTARY_PROFILE:?Set the notarytool keychain profile}"
    [[ $LC_MAC_APPLICATION_ID == 'Developer ID Application:'* && $LC_MAC_INSTALLER_ID == 'Developer ID Installer:'* ]] || die 'Use the full Developer ID identity names.'
    if [[ $# -eq 0 ]]; then
        : "${LC_MAC_PACE_SIGN:?Set the local AAX signing adapter or pass --without-aax}"
        : "${LC_MAC_PACE_VERIFY:?Set the local AAX verification adapter}"
        with_aax=true
    fi
fi

release_checkout macos
formats='VST3;AU;AUv3;Standalone'
targets=(LoudnessControl_VST3 LoudnessControl_AU LoudnessControl_Standalone)
if $with_aax; then formats+=';AAX'; targets+=(LoudnessControl_AAX); fi
cmake --preset macos "-DLOUDNESS_FORMATS=$formats" -DLOUDNESS_COPY_PLUGIN_AFTER_BUILD=OFF
cmake --build --preset macos-release --target "${targets[@]}" --parallel -- CODE_SIGNING_ALLOWED=NO

artifacts="$run/cmake/macos/LoudnessControl_artefacts/Release"
mkdir -p "$run/components" "$run/resources"
cmake "-DOUTPUT_DIR=$run/resources" "-DFORMATS=$formats" -P packaging/Notices.cmake
cp "$root/Resources/Branding/InstallerSidebar.png" "$run/resources/"

verify_slices() {
    local bundle=$1 binary slices found=false
    while IFS= read -r -d '' binary; do
        if [[ $(file -b "$binary") == *Mach-O* ]]; then
            found=true
            slices=$(xcrun lipo -archs "$binary")
            printf '%s: %s\n' "$binary" "$slices"
            [[ " $slices " == *' arm64 '* && " $slices " == *' x86_64 '* ]] || die "Missing universal slice: $binary"
        fi
    done < <(find "$bundle" -type f -print0)
    $found || die "No Mach-O executable found in $bundle"
}

sign_bundle() {
    local bundle=$1 item
    local args=(--force --sign "$LC_MAC_APPLICATION_ID" --timestamp --options runtime)
    # Sign loose dylibs and nested code first. Bundle signing seals each main executable.
    while IFS= read -r -d '' item; do
        case "$item" in
            *.appex) codesign "${args[@]}" --entitlements "$root/packaging/apple/AUv3.entitlements" "$item" ;;
            *.app) codesign "${args[@]}" --entitlements "$root/packaging/apple/Standalone.entitlements" "$item" ;;
            *.framework) codesign "${args[@]}" "$item" ;;
            *.dylib) if [[ ! -L $item ]]; then codesign "${args[@]}" "$item"; fi ;;
        esac
    done < <(find "$bundle" -depth \( -name '*.appex' -o -name '*.app' -o -name '*.framework' -o -name '*.dylib' \) -print0)
    case "$bundle" in *.vst3|*.component) codesign "${args[@]}" "$bundle" ;; esac
}

component() {
    local id=$1 from=$2 destination=$3 payload="$run/payload-$1" bundle plist info
    [[ -d $from ]] || die "Missing release bundle: $from"
    mkdir -p "$payload"
    bundle="$payload/${from##*/}"
    ditto "$from" "$bundle"
    mkdir -p "$bundle/Contents/Resources"
    cp "$run/resources/LoudnessControl-Notices.txt" "$bundle/Contents/Resources/"
    plist="$bundle/Contents/Info.plist"
    [[ -f "$bundle/Contents/MacOS/$(/usr/libexec/PlistBuddy -c 'Print CFBundleExecutable' "$plist")" ]] || die "Missing main executable: $bundle"
    if [[ $id == standalone ]]; then
        local extensions=("$bundle"/Contents/PlugIns/*.appex)
        local frameworks=("$bundle"/Contents/Frameworks/*.framework)
        [[ ${#extensions[@]} -eq 1 && -d ${extensions[0]} && -d ${frameworks[0]} ]] || die 'The standalone bundle is missing its JUCE AUv3 extension or framework.'
        plist="${extensions[0]}/Contents/Info.plist"
        [[ -f "${extensions[0]}/Contents/MacOS/$(/usr/libexec/PlistBuddy -c 'Print CFBundleExecutable' "$plist")" ]] || die 'The embedded extension is missing its executable.'
    fi
    if [[ $mode == release ]]; then
        if [[ $id == aax ]]; then
            "$LC_MAC_PACE_SIGN" "$bundle"
            "$LC_MAC_PACE_VERIFY" "$bundle"
        else
            sign_bundle "$bundle"
        fi
        codesign --verify --deep --strict --verbose=2 "$bundle"
        info=$(codesign -d --verbose=4 "$bundle" 2>&1)
        [[ $info == *'Authority=Developer ID Application:'* && $info == *'Timestamp='* && $info == *'(runtime)'* ]] || die "Missing timestamped hardened Developer ID signature: $bundle"
    fi
    verify_slices "$bundle"
    plist="$run/$id.plist"
    pkgbuild --analyze --root "$payload" "$plist"
    /usr/libexec/PlistBuddy -c 'Set :0:BundleIsRelocatable false' "$plist"
    pkgbuild --root "$payload" --component-plist "$plist" --ownership recommended \
        --identifier "com.JaimeShirazi.LoudnessControl.pkg.$id" --version "$version" \
        --install-location "$destination" "$run/components/$id.pkg"
}

component vst3 "$artifacts/VST3/Loudness Control.vst3" '/Library/Audio/Plug-Ins/VST3'
component au "$artifacts/AU/Loudness Control.component" '/Library/Audio/Plug-Ins/Components'
component standalone "$artifacts/Standalone/Loudness Control.app" '/Applications'
if $with_aax; then
    component aax "$artifacts/AAX/Loudness Control.aaxplugin" '/Library/Application Support/Avid/Audio/Plug-Ins'
    sed "s/@VERSION@/$version/g" packaging/apple/Distribution.xml > "$run/Distribution.xml"
else
    sed -e '/<!-- AAX_PROFILE -->/d' -e "s/@VERSION@/$version/g" packaging/apple/Distribution.xml > "$run/Distribution.xml"
fi

name="LoudnessControl-$version-macOS-universal"
if [[ $mode == release ]]; then
    pending="$run/pending/$name.pkg"
    mkdir -p "$run/pending"
    productbuild --distribution "$run/Distribution.xml" --package-path "$run/components" \
        --resources "$run/resources" --sign "$LC_MAC_INSTALLER_ID" "$pending"
    xcrun notarytool submit "$pending" --keychain-profile "$LC_MAC_NOTARY_PROFILE" --wait --output-format json > "$run/notarization.json"
    cat "$run/notarization.json"
    [[ $(plutil -extract status raw -o - "$run/notarization.json") == Accepted ]] || die 'Apple did not accept notarization.'
    xcrun stapler staple "$pending"
    xcrun stapler validate "$pending"
    pkgutil --check-signature "$pending"
    spctl --assess --type install --verbose=4 "$pending"
    mv "$pending" "$run/$name.pkg"
    (cd "$run" && shasum -a 256 "$name.pkg" > "$name.pkg.sha256")
else
    productbuild --distribution "$run/Distribution.xml" --package-path "$run/components" \
        --resources "$run/resources" "$run/$name-SMOKE.pkg"
fi
printf 'Installer and build log: %s\nShipped formats: %s\n' "$run" "$formats"
