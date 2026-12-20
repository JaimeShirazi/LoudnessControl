#!/bin/bash
set -euo pipefail
shopt -s nullglob

usage() {
    cat <<'EOF'
Usage: ./BuildMac.sh [--installer | --artifacts] [--install] [--auv2 | --auv3] [--sign-aax | --no-sign-aax] [--release]

Run without options in a terminal to choose the build options interactively.

  --installer    Make a local test setup disk image (default).
  --artifacts    Export the individual universal bundles.
  --install      With --artifacts, also install the built bundles system-wide.
  --auv2         Preselect Audio Unit v2 with Standalone (installer default).
  --auv3         Preselect Audio Unit v3 with Standalone (direct install default).
  --sign-aax     PACE-sign AAX using Eden wraptool and a Developer ID Application identity.
  --no-sign-aax  Build development-only AAX locally and omit it from public releases (default).
  --release      Make a signed, notarized setup disk image and matching source archive.

For --release, put developerID_application.cer, developerID_installer.cer,
appleId.txt, teamId.txt and appSpecificPassword.txt in Signing/.
Existing Keychain setups can set LC_MAC_APPLICATION_IDENTITY,
LC_MAC_INSTALLER_IDENTITY and LC_MAC_NOTARY_PROFILE. Set LC_MAC_WRAPTOOL to
override the Eden tool location.
EOF
}

die() { printf 'BuildMac: %s\n' "$*" >&2; exit 1; }

ask_yes_no() {
    local prompt="$1" default="$2" answer
    while true; do
        read -r -p "$prompt " answer || die 'Input closed before build options were selected.'
        case "${answer:-$default}" in
            [Yy]|[Yy][Ee][Ss]) return 0 ;;
            [Nn]|[Nn][Oo]) return 1 ;;
            *) printf '%s\n' 'Enter yes or no.' ;;
        esac
    done
}

interactive=0
if [[ $# == 0 && -t 0 ]]; then interactive=1; fi
mode=installer
install=0
sign_aax=0
release=0
au_version=''
while [[ $# -gt 0 ]]; do
    case "$1" in
        --installer) mode=installer ;;
        --artifacts) mode=artifacts ;;
        --install) install=1 ;;
        --auv2) au_version=2 ;;
        --auv3) au_version=3 ;;
        --sign-aax) sign_aax=1 ;;
        --no-sign-aax) sign_aax=0 ;;
        --release) release=1 ;;
        -h|--help) usage; exit 0 ;;
        *) die "Unknown option $1. See --help." ;;
    esac
    shift
done
[[ "$mode" == artifacts || "$install" == 0 ]] || die '--install requires --artifacts.'
[[ "$mode" == installer || "$release" == 0 ]] || die '--release requires --installer.'
[[ "$(uname -s)" == Darwin ]] || die 'Run this script on macOS.'
[[ "$EUID" != 0 ]] || die 'Run as your normal user. The install step requests administrator access.'

if (( interactive )); then
    if ask_yes_no 'Build the macOS installer? [Y/n]' y; then
        if ask_yes_no 'Sign and notarize the installer for public release? [y/N]' n; then release=1; fi
    else
        mode=artifacts
        if ask_yes_no 'Install the built bundles in their default locations? [y/N]' n; then install=1; fi
        if (( install )) && ask_yes_no 'Prefer Compatibility (AUv2) if your host cannot use AUv3? [y/N]' n; then au_version=2; fi
    fi
    if ask_yes_no 'Sign AAX with PACE for regular Pro Tools (requires Developer ID Application)? [y/N]' n; then
        sign_aax=1
    fi
fi

if [[ -z "$au_version" ]]; then
    if [[ "$mode" == installer ]]; then au_version=2; else au_version=3; fi
fi

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
root="$PWD"
build_root="$root/build/macos"
mkdir -p "$build_root"
lock="$build_root/.build-lock"
mkdir "$lock" 2>/dev/null || die "Another build is using $lock. If it was interrupted, remove the empty lock directory."
work=''
cleanup() {
    if [[ -n "$work" ]]; then rm -rf -- "$work"; fi
    rmdir -- "$lock"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
work=$(mktemp -d "$build_root/.staging.XXXXXX")

cmake=$(command -v cmake || true)
if [[ -z "$cmake" ]]; then cmake=/Applications/CMake.app/Contents/bin/cmake; fi
[[ -x "$cmake" ]] || die 'Install CMake 3.22 or newer and put it on PATH.'
if [[ -z "${DEVELOPER_DIR:-}" && ! -x "$(xcode-select -p 2>/dev/null)/usr/bin/xcodebuild" ]]; then
    export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
fi
developer_dir=$(xcode-select -p 2>/dev/null) || die 'Install full Xcode or set DEVELOPER_DIR to its Contents/Developer directory.'
[[ -x "$developer_dir/usr/bin/xcodebuild" ]] || die 'Select full Xcode using DEVELOPER_DIR or xcode-select.'
if ! xcodebuild -checkFirstLaunchStatus >/dev/null 2>&1; then
    printf '%s\n' 'Completing Xcode first-launch setup. macOS may request your administrator password.'
    sudo /usr/bin/env DEVELOPER_DIR="$developer_dir" /usr/bin/xcodebuild -runFirstLaunch
fi
macos_sdk=$(xcrun --sdk macosx --show-sdk-path)

signing_dir="$root/Signing"

read_signing_value() {
    local value
    [[ -r "$1" ]] || die "Missing or unreadable $1."
    value=$(< "$1")
    value=${value%$'\r'}
    [[ -n "$value" && "$value" != *[$'\r\n']* ]] || die "Expected a single nonempty line in $1."
    printf '%s\n' "$value"
}

find_developer_id_identity() {
    local fingerprint="$1"
    shift
    security find-identity "$@" | awk -F '"' -v hash="$fingerprint" '
        !found && toupper($1) ~ ("[[:space:]]" hash "[[:space:]]+$") { print $2 $3; found = 1 }
    '
}

install_developer_id_g2_intermediate() {
    local certificate="$1" issuer intermediate="$work/DeveloperIDG2CA.cer"
    issuer=$(/usr/bin/openssl x509 -inform DER -in "$certificate" -noout -issuer -nameopt RFC2253) || return 1
    [[ "$issuer" == *'CN=Developer ID Certification Authority'* && ",${issuer#*=}," == *',OU=G2,'* ]] || return 1

    printf '%s\n' 'Checking the Apple Developer ID G2 intermediate certificate.' >&2
    /usr/bin/curl --fail --silent --show-error --location --proto '=https' --proto-redir '=https' \
        --connect-timeout 15 --max-time 60 --output "$intermediate" \
        'https://www.apple.com/certificateauthority/DeveloperIDG2CA.cer' || return 1

    # Supply the intermediate as part of the chain, leaving the system trust anchors in use.
    security verify-cert -L -p basic -c "$certificate" -c "$intermediate" >&2 || return 1
    security import "$intermediate" -t cert >&2
}

import_developer_id() {
    local certificate="$1" kind="$2" team_id="$3" fingerprint identity validation_error
    [[ -r "$certificate" ]] || die "Missing or unreadable $certificate."
    fingerprint=$(/usr/bin/openssl x509 -inform DER -in "$certificate" -noout -fingerprint -sha1) ||
        die "Could not read the certificate in $certificate."
    fingerprint=${fingerprint#*=}
    fingerprint=${fingerprint//:/}
    [[ "$fingerprint" =~ ^[0-9A-F]{40}$ ]] || die "Could not identify the certificate in $certificate."

    identity=$(find_developer_id_identity "$fingerprint" -v)
    # A certificate can already exist in Keychain even if its identity is unusable.
    if [[ -z "$identity" ]] && ! security find-certificate -a -Z 2>/dev/null | awk -v hash="$fingerprint" '
        $1 == "SHA-1" && $2 == "hash:" && toupper($3) == hash { found = 1 }
        END { exit !found }
    '; then
        security import "$certificate" -t cert >&2 || die "Could not import ${certificate##*/} into Keychain."
        identity=$(find_developer_id_identity "$fingerprint" -v)
    fi

    if [[ -z "$identity" ]]; then
        local rejected_identity
        rejected_identity=$(find_developer_id_identity "$fingerprint")
        [[ -n "$rejected_identity" ]] || die "Keychain has no identity for ${certificate##*/}. Verify that this exact certificate and its private key are in the same unlocked keychain on the user search list."
        if [[ "$rejected_identity" == *' (CSSMERR_TP_NOT_TRUSTED)' ]] && install_developer_id_g2_intermediate "$certificate"; then
            identity=$(find_developer_id_identity "$fingerprint" -v)
            if [[ -z "$identity" ]]; then rejected_identity=$(find_developer_id_identity "$fingerprint"); fi
        fi
        if [[ -z "$identity" ]]; then
            validation_error=''
            if [[ "$rejected_identity" =~ \((CSSMERR_[A-Z0-9_]+)\)$ ]]; then
                validation_error=" (${BASH_REMATCH[1]})"
            fi
            die "Keychain found the identity for ${certificate##*/}, but macOS rejected it$validation_error. Check its validity dates and trust chain in Keychain Access."
        fi
    fi
    [[ "$identity" == "$kind: "* ]] || die "${certificate##*/} is not a $kind certificate."
    [[ "$identity" == *" ($team_id)" ]] || die "The Team ID on ${certificate##*/} does not match Signing/teamId.txt."
    printf '%s\n' "$identity"
}

store_notary_credentials() (
    set +x
    local apple_id password_file="$signing_dir/appSpecificPassword.txt"
    apple_id=$(read_signing_value "$signing_dir/appleId.txt") || exit 1
    [[ -r "$password_file" ]] || die "Missing or unreadable $password_file."
    printf '%s\n' 'Validating and storing Apple notarization credentials in Keychain.'

    # notarytool reads its secure prompt from a terminal. Feed that prompt
    # through a pseudoterminal to keep the password out of command arguments.
    /usr/bin/expect -N -n -f /dev/fd/3 "$notary_profile" --apple-id "$apple_id" --team-id "$1" \
        < "$password_file" 3<<'EXPECT' || die 'Could not store notarization credentials. Check the Apple ID, Team ID, app-specific password, and Keychain access.'
set timeout 120
log_user 0
set password [string trim [read stdin]]
if {$password eq "" || [regexp {\s} $password]} { exit 1 }
spawn -noecho /usr/bin/xcrun notarytool store-credentials {*}$argv
expect {
    -re {App-specific password[^\r\n]*:} { send -- "$password\r" }
    timeout { exit 1 }
    eof { exit 1 }
}
unset password
expect {
    eof {
        set child [wait]
        if {[llength $child] != 4 || [lindex $child 2] != 0} { exit 1 }
        exit [lindex $child 3]
    }
    timeout { exit 1 }
}
EXPECT
)

application_identity=${LC_MAC_APPLICATION_IDENTITY:-}
installer_identity=${LC_MAC_INSTALLER_IDENTITY:-}
notary_profile=${LC_MAC_NOTARY_PROFILE:-}
if (( release )); then
    xcrun --find notarytool >/dev/null
    if [[ -z "$application_identity" || -z "$installer_identity" || -z "$notary_profile" ]]; then
        team_id=$(read_signing_value "$signing_dir/teamId.txt")
        [[ "$team_id" =~ ^[A-Z0-9]{10}$ ]] || die 'Expected a 10-character Apple Team ID in Signing/teamId.txt.'
        if [[ -z "$application_identity" ]]; then
            application_identity=$(import_developer_id "$signing_dir/developerID_application.cer" 'Developer ID Application' "$team_id")
        fi
        if [[ -z "$installer_identity" ]]; then
            installer_identity=$(import_developer_id "$signing_dir/developerID_installer.cer" 'Developer ID Installer' "$team_id")
        fi
        if [[ -z "$notary_profile" ]]; then
            notary_profile=LoudnessControl-notary
            store_notary_credentials "$team_id"
        fi
    fi
fi

wraptool=${LC_MAC_WRAPTOOL:-/Applications/PACEAntiPiracy/Eden/Fusion/Current/bin/wraptool}
if (( sign_aax )); then
    pace_config="$signing_dir/Config.secure.macos"
    pace_first_use=0
    pace_identity="$application_identity"
    if [[ -f "$pace_config" ]]; then
        chmod 600 "$pace_config"
        {
            IFS= read -r pace_account
            IFS= read -r pace_customer_number
            IFS= read -r pace_customer_name
            IFS= read -r saved_pace_identity
        } < "$pace_config" || die "Incomplete PACE settings in $pace_config. Remove the file to repeat setup."
        pace_identity="${pace_identity:-$saved_pace_identity}"
    else
        pace_first_use=1
        [[ -t 0 ]] || die 'Run --sign-aax interactively for first-time PACE setup.'
    fi

    if [[ -z "$pace_identity" ]] && (( interactive && ! release )); then
        IFS= read -r -p 'Developer ID Application identity (Enter for development AAX): ' pace_identity ||
            die 'Input closed before the AAX signing option was selected.'
        if [[ -z "$pace_identity" ]]; then
            sign_aax=0
            printf '%s\n' 'Continuing with development AAX for Pro Tools Developer.'
        fi
    elif [[ -z "$pace_identity" && -t 0 ]]; then
        IFS= read -r -p 'Developer ID Application identity: ' pace_identity
    fi

    if (( sign_aax )); then
        [[ -n "$pace_identity" ]] || die 'PACE signing requires a Developer ID Application identity. Set LC_MAC_APPLICATION_IDENTITY or build with --no-sign-aax.'
        [[ -x "$wraptool" ]] || die 'Install the PACE Eden SDK or set LC_MAC_WRAPTOOL to wraptool.'
        if (( pace_first_use )); then
            IFS= read -r -p 'iLok username: ' pace_account
            IFS= read -r -p 'PACE customer number: ' pace_customer_number
            IFS= read -r -p 'PACE customer name: ' pace_customer_name
        fi
        [[ -n "$pace_account" && -n "$pace_customer_number" && -n "$pace_customer_name" ]] ||
            die 'PACE signing requires an iLok username, customer number and customer name.'
    fi
fi

if [[ ! -f JUCE/CMakeLists.txt || ! -f ThirdParty/HarfBuzz/src/harfbuzz-subset.cc ]]; then
    [[ -e .git ]] || die 'The source tree is missing JUCE or HarfBuzz. Use the complete source archive.'
    printf '%s\n' 'Initialising pinned JUCE and HarfBuzz sources.'
    git submodule update --init --recursive
fi

if (( interactive )); then
    version_pattern='^([[:blank:]]*project\([[:blank:]]*LoudnessControl[[:blank:]]+VERSION[[:blank:]]+)([0-9]+\.[0-9]+\.[0-9]+)([[:blank:]]+LANGUAGES[[:blank:]])'
    current_version=$(sed -nE "s/${version_pattern}.*/\\2/p" CMakeLists.txt)
    [[ "$current_version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] ||
        die 'Expected exactly one LoudnessControl project version in CMakeLists.txt.'
    read -r -p "Build version [$current_version] (Enter to keep) " requested_version ||
        die 'Input closed before the build version was selected.'
    requested_version=${requested_version:-$current_version}
    part='(0|[1-9][0-9]{0,2})'
    if [[ ! "$requested_version" =~ ^$part\.$part\.$part$ ]] ||
       (( BASH_REMATCH[1] > 255 || BASH_REMATCH[2] > 255 || BASH_REMATCH[3] > 255 )); then
        die 'Use MAJOR.MINOR.PATCH with each component between 0 and 255 (no leading zeros).'
    fi
    if [[ "$requested_version" != "$current_version" ]]; then
        sed -i '' -E "s/$version_pattern/\\1$requested_version\\3/" CMakeLists.txt
        printf 'Project version updated: %s -> %s\n' "$current_version" "$requested_version"
    fi
fi

formats='VST3;AU;AUv3;Standalone'
if (( ! release || sign_aax )); then formats+=';AAX'; fi
export LOUDNESS_CMAKE_SCOPE=macos/
printf '%s\n' 'Building universal Release bundles for macOS 13 and later.'
build_log="$build_root/build.log"
if ! "$cmake" --preset macos "-DLOUDNESS_FORMATS=$formats" -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO 2>&1 | tee "$build_log"; then
    die "CMake configuration failed. See $build_log."
fi
if ! "$cmake" --build --preset macos-release --target LoudnessControl_All --parallel -- ONLY_ACTIVE_ARCH=NO 2>&1 | tee -a "$build_log"; then
    die "Compilation failed. See $build_log for the compiler diagnostics."
fi

products="$build_root/cmake/macos/LoudnessControl_artefacts"
stage="$work/artefacts"
mkdir -p "$stage"

keys=(vst3 au standalone)
paths=('/Library/Audio/Plug-Ins/VST3' '/Library/Audio/Plug-Ins/Components' '/Applications')
bundle_names=('Loudness Control.vst3' 'Loudness Control.component' 'Loudness Control.app')
product_dirs=(VST3 AU Standalone.noindex)
if [[ "$formats" == *';AAX' ]]; then
    keys+=(aax)
    if (( sign_aax )); then aax_title='AAX'; else aax_title='AAX (development only)'; fi
    paths+=('/Library/Application Support/Avid/Audio/Plug-Ins')
    bundle_names+=('Loudness Control.aaxplugin')
    product_dirs+=(AAX)
fi

app="$stage/Loudness Control.app"
for i in "${!keys[@]}"; do
    source="$products/Release/${product_dirs[i]}/${bundle_names[i]}"
    [[ -d "$source" ]] || die "Missing build result $source."
    ditto "$source" "$stage/${bundle_names[i]}"
done

version=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$app/Contents/Info.plist")
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "Unexpected project version $version."
name="LoudnessControl-$version-macOS-universal"
source_archive="LoudnessControl-$version-macOS-source.zip"
source_url="https://github.com/JaimeShirazi/LoudnessControl/releases/download/v$version/$source_archive"

if [[ "$mode" == installer || "$install" == 1 ]]; then
    "$cmake" "-DOUTPUT_DIR=$work/notices" "-DFORMATS=$formats" \
        "-DLOUDNESS_SOURCE_URL=$source_url" -P cmake/Notices.cmake
    for bundle in "$stage"/*; do
        mkdir -p "$bundle/Contents/Resources"
        cp "$work/notices/LoudnessControl-Notices.txt" "$bundle/Contents/Resources/"
    done
fi

sign_with_pace() (
    # Disable tracing before handling the first-use password. Eden stores it in Keychain.
    set +x
    signing_args=(sign --account "$pace_account" --customernumber "$pace_customer_number" --customername "$pace_customer_name"
        --productname 'Loudness Control' --signid "$pace_identity" --dsigharden --in "$1")
    if (( pace_first_use )); then
        IFS= read -rs -p 'iLok password: ' password
        printf '\n'
        [[ -n "$password" ]] || die 'An iLok password is required for first-time setup.'
        "$wraptool" "${signing_args[@]}" --password "$password"
        unset password
    else
        "$wraptool" "${signing_args[@]}"
    fi
    "$wraptool" verify --in "$1"
    if (( pace_first_use )); then
        umask 077
        mkdir -p "$root/Signing"
        settings=$(mktemp "$pace_config.XXXXXX")
        printf '%s\n' "$pace_account" "$pace_customer_number" "$pace_customer_name" "$pace_identity" > "$settings"
        mv -f "$settings" "$pace_config"
    fi
)

sign_code() {
    if (( release )); then
        codesign --force --sign "$application_identity" --timestamp --options runtime "$@"
    else
        codesign --force --sign - --timestamp=none "$@"
    fi
}

printf '%s\n' 'Signing and checking staged bundles.'
extensions=("$app"/Contents/PlugIns/*.appex)
frameworks=("$app"/Contents/Frameworks/*.framework)
[[ ${#extensions[@]} == 1 && -d "$app/Contents/PlugIns/Loudness Control.appex" &&
   -d "$app/Contents/Frameworks/LoudnessControl_AUv3_Framework.framework" ]] ||
    die 'Expected an embedded AUv3 and its framework in the standalone app.'
for framework in "${frameworks[@]}"; do sign_code "$framework"; done
auv3_entitlements="$products/JuceLibraryCode/LoudnessControl_AUv3.entitlements"
[[ "$(/usr/libexec/PlistBuddy -c 'Print :com.apple.security.app-sandbox' "$auv3_entitlements")" == true ]] ||
    die 'The generated AUv3 entitlements must enable App Sandbox.'
sign_code --entitlements "$auv3_entitlements" "${extensions[0]}"
sign_code --entitlements macOS/Standalone.entitlements "$app"

verification_bundles=("$stage"/*)
if [[ "$mode" == installer || "$install" == 1 ]]; then
    # Sign the plain app as a separate payload so switching to AUv2 replaces
    # the old app bundle without modifying its sealed contents after install.
    plain_app="$work/plain/Loudness Control.app"
    mkdir -p "${plain_app%/*}"
    ditto "$app" "$plain_app"
    rm -rf -- "$plain_app/Contents/PlugIns/Loudness Control.appex" \
        "$plain_app/Contents/Frameworks/LoudnessControl_AUv3_Framework.framework"
    sign_code --entitlements macOS/Standalone.entitlements "$plain_app"
    verification_bundles+=("$plain_app")
fi

for bundle in "$stage"/*.vst3 "$stage"/*.component "$stage"/*.aaxplugin; do
    if [[ "$bundle" == *.aaxplugin && "$sign_aax" == 1 ]]; then
        sign_with_pace "$bundle"
    else
        sign_code "$bundle"
    fi
done
for bundle in "${verification_bundles[@]}"; do
    codesign --verify --deep --strict "$bundle"
    while IFS= read -r -d '' binary; do
        if [[ "$(file -b "$binary")" == *Mach-O* ]]; then
            architectures=$(xcrun lipo -archs "$binary") || die "Could not read architectures in $binary."
            [[ " $architectures " == *' arm64 '* && " $architectures " == *' x86_64 '* ]] ||
                die "Expected arm64 and x86_64 in $binary. Found $architectures."
        fi
    done < <(find "$bundle" -type f -print0)
done

build_package() {
    local output="$1" i key package_id payload icon component_plist bundle destination
    local resources="$work/resources" packages="$work/packages"
    local package_prefix=com.JaimeShirazi.LoudnessControl.pkg
    local package_keys=("${keys[@]}" auv3)
    local compat_selected=false
    if [[ "$au_version" == 2 ]]; then compat_selected=true; fi
    mkdir -p "$resources" "$packages"
    icon="$app/Contents/Resources/AppleIcon.icns"
    if [[ ! -f "$icon" ]]; then icon="$app/Contents/Resources/AppIcon.icns"; fi
    if [[ ! -f "$icon" ]]; then icon="$root/Resources/Branding/AppIcon.png"; fi
    sips -s format png -Z 96 "$icon" --out "$resources/InstallerIcon.png" >/dev/null

    for i in "${!package_keys[@]}"; do
        key="${package_keys[i]}"
        payload="$work/payload-$key"
        package_id="$package_prefix.$key"
        component_plist="$work/$key.plist"
        case "$key" in
            standalone) bundle="$plain_app"; destination=/Applications ;;
            auv3) bundle="$app"; destination=/Applications ;;
            *) bundle="$stage/${bundle_names[i]}"; destination="${paths[i]}" ;;
        esac
        mkdir "$payload"
        ditto "$bundle" "$payload/${bundle##*/}"
        pkgbuild --analyze --root "$payload" "$component_plist"
        if /usr/libexec/PlistBuddy -c 'Print :0:BundleIsRelocatable' "$component_plist" >/dev/null 2>&1; then
            /usr/libexec/PlistBuddy -c 'Set :0:BundleIsRelocatable false' "$component_plist"
        fi
        case "$key" in
            au|standalone|auv3)
                /usr/libexec/PlistBuddy -c 'Set :0:BundleOverwriteAction upgrade' \
                    -c 'Set :0:BundleIsVersionChecked false' "$component_plist"
                ;;
        esac
        local component_args=(--root "$payload" --component-plist "$component_plist" --ownership recommended
            --compression latest --min-os-version 13.0
            --identifier "$package_id" --version "$version" --install-location "$destination")
        if [[ "$key" == auv3 ]]; then component_args+=(--scripts "$root/macOS/AUv3Installer"); fi
        pkgbuild "${component_args[@]}" "$packages/$key.pkg"
    done
    pkgbuild --nopayload --scripts "$root/macOS/AudioUnitRefresh" \
        --identifier "$package_prefix.audio-refresh" --version "$version" "$packages/audio-refresh.pkg"

    {
        cat <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Loudness Control</title>
    <options customize="always" hostArchitectures="arm64,x86_64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check><allowed-os-versions><os-version min="13.0"/></allowed-os-versions></volume-check>
    <background file="InstallerIcon.png" mime-type="image/png" alignment="bottomleft" scaling="none"/>
    <choices-outline>
EOF
        printf '        <line choice="%s"/>\n' vst3 audio compat
        if [[ -n "${aax_title:-}" ]]; then printf '        <line choice="aax"/>\n'; fi
        cat <<EOF
    </choices-outline>
    <choice id="vst3" title="VST3" description="/Library/Audio/Plug-Ins/VST3">
        <pkg-ref id="$package_prefix.vst3"/>
    </choice>
    <choice id="audio" title="Standalone + Audio Unit (AUv3)" start_selected="true"
            description="Installs Standalone in /Applications with the selected Audio Unit. This replaces the other Loudness Control Audio Unit.">
        <pkg-ref id="$package_prefix.standalone"/>
        <pkg-ref id="$package_prefix.au"/>
        <pkg-ref id="$package_prefix.auv3"/>
        <pkg-ref id="$package_prefix.audio-refresh"/>
    </choice>
    <choice id="compat" title="&#x2003;Prefer Compatibility (AUv2)" start_selected="$compat_selected" enabled="choices.audio.selected"
            description="Use this if AUv3 does not work in your host or your host cannot use AUv3. Installs AUv2 in /Library/Audio/Plug-Ins/Components and Standalone in /Applications.">
        <pkg-ref id="$package_prefix.au"/>
    </choice>
EOF
        if [[ -n "${aax_title:-}" ]]; then
            printf '    <choice id="aax" title="%s" description="/Library/Application Support/Avid/Audio/Plug-Ins">\n' "$aax_title"
            printf '        <pkg-ref id="%s.aax"/>\n    </choice>\n' "$package_prefix"
        fi
        for key in "${package_keys[@]}"; do
            case "$key" in
                au|standalone)
                    printf '    <pkg-ref id="%s.%s" version="%s" active="choices.audio.selected &amp;&amp; choices.compat.selected">%s.pkg</pkg-ref>\n' "$package_prefix" "$key" "$version" "$key"
                    ;;
                auv3)
                    printf '    <pkg-ref id="%s.auv3" version="%s" active="choices.audio.selected &amp;&amp; !choices.compat.selected">auv3.pkg</pkg-ref>\n' "$package_prefix" "$version"
                    ;;
                *)
                    printf '    <pkg-ref id="%s.%s" version="%s">%s.pkg</pkg-ref>\n' "$package_prefix" "$key" "$version" "$key"
                    ;;
            esac
        done
        printf '    <pkg-ref id="%s.audio-refresh" version="%s">audio-refresh.pkg</pkg-ref>\n' "$package_prefix" "$version"
        printf '</installer-gui-script>\n'
    } > "$work/Distribution.xml"

    local args=(--distribution "$work/Distribution.xml" --package-path "$packages" --resources "$resources")
    if (( release )); then args+=(--sign "$installer_identity" --timestamp); fi
    productbuild "${args[@]}" "$output"
}

build_setup_image() {
    local image="$1" setup_app="$work/image/Loudness Control Setup.app"
    local contents="$setup_app/Contents" arch icon key value image_help
    local resources="$contents/Resources" executable="$contents/MacOS/LoudnessControlSetup"
    local aax_available=false aax_signed=false default_auv2=false aax_bytes=0
    local vst3_bytes auv2_bytes auv3_bytes

    mkdir -p "$resources" "${executable%/*}"
    mv "$pkg" "$resources/Payload.pkg"
    cp "$work/notices/LoudnessControl-Notices.txt" "$resources/"
    vst3_bytes=$(du -sk "$stage/Loudness Control.vst3" | awk '{printf "%.0f\n", $1 * 1024}')
    auv2_bytes=$(du -sk "$plain_app" "$stage/Loudness Control.component" | awk '{sum += $1} END {printf "%.0f\n", sum * 1024}')
    auv3_bytes=$(du -sk "$app" | awk '{printf "%.0f\n", $1 * 1024}')
    if [[ -d "$stage/Loudness Control.aaxplugin" ]]; then
        aax_available=true
        aax_bytes=$(du -sk "$stage/Loudness Control.aaxplugin" | awk '{printf "%.0f\n", $1 * 1024}')
        if (( sign_aax )); then aax_signed=true; fi
    fi
    if [[ "$au_version" == 2 ]]; then default_auv2=true; fi

    cat > "$resources/SetupInfo.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
    <key>version</key><string>$version</string>
    <key>aaxAvailable</key><$aax_available/>
    <key>aaxSigned</key><$aax_signed/>
    <key>defaultAUv2</key><$default_auv2/>
    <key>vst3Bytes</key><integer>$vst3_bytes</integer>
    <key>auv2Bytes</key><integer>$auv2_bytes</integer>
    <key>auv3Bytes</key><integer>$auv3_bytes</integer>
    <key>aaxBytes</key><integer>$aax_bytes</integer>
</dict></plist>
EOF
    cat > "$contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
    <key>CFBundleIdentifier</key><string>com.JaimeShirazi.LoudnessControl.Setup</string>
    <key>CFBundleName</key><string>Loudness Control Setup</string>
    <key>CFBundleExecutable</key><string>LoudnessControlSetup</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>$version</string>
    <key>CFBundleVersion</key><string>$version</string>
    <key>LSMinimumSystemVersion</key><string>13.0</string>
    <key>NSHighResolutionCapable</key><true/>
</dict></plist>
EOF

    # Use the same Xcode-compiled Icon Composer assets and legacy icon as Standalone.
    for icon in "$app"/Contents/Resources/*.icns "$app"/Contents/Resources/*.car; do
        cp "$icon" "$resources/"
    done
    for key in CFBundleIconFile CFBundleIconName; do
        if value=$(/usr/libexec/PlistBuddy -c "Print :$key" "$app/Contents/Info.plist" 2>/dev/null) && [[ -n "$value" ]]; then
            /usr/libexec/PlistBuddy -c "Add :$key string $value" "$contents/Info.plist"
        fi
    done

    for arch in arm64 x86_64; do
        xcrun --sdk macosx swiftc -swift-version 5 -parse-as-library -O -sdk "$macos_sdk" -target "$arch-apple-macos13.0" \
            "$root/macOS/Setup.swift" -o "$work/setup-$arch"
    done
    xcrun lipo -create "$work/setup-arm64" "$work/setup-x86_64" -output "$executable"
    chmod +x "$executable"
    sign_code "$setup_app"
    codesign --verify --deep --strict "$setup_app"
    image_help=$(/usr/sbin/diskutil image create from --help 2>&1) || true
    if [[ "$image_help" == *--volumeName* && "$image_help" == *UDZO* ]]; then
        /usr/sbin/diskutil image create from --format UDZO --volumeName 'Loudness Control Setup' "$work/image" "$image"
    else
        /usr/bin/hdiutil create -fs HFS+ -format UDZO -volname 'Loudness Control Setup' -srcfolder "$work/image" "$image"
    fi
    if (( release )); then codesign --sign "$application_identity" --timestamp "$image"; fi
}

notarize_and_staple() {
    local artifact="$1" result="$work/notary-${1##*/}.plist" submission_id
    printf 'Submitting %s for Apple notarization.\n' "${artifact##*/}"
    if ! xcrun notarytool submit "$artifact" --keychain-profile "$notary_profile" --wait --output-format plist > "$result" ||
       [[ "$(/usr/libexec/PlistBuddy -c 'Print :status' "$result")" != Accepted ]]; then
        if [[ -s "$result" ]]; then /usr/libexec/PlistBuddy -c 'Print' "$result" >&2; fi
        die "Apple notarization failed for ${artifact##*/}. Use the submission ID with notarytool log and the $notary_profile Keychain profile."
    fi
    submission_id=$(/usr/libexec/PlistBuddy -c 'Print :id' "$result")
    printf 'Apple accepted %s (%s).\n' "${artifact##*/}" "$submission_id"
    xcrun stapler staple "$artifact"
    xcrun stapler validate "$artifact"
}

if [[ "$mode" == installer || "$install" == 1 ]]; then
    printf '%s\n' 'Assembling the macOS installer.'
    pkg="$work/$name.pkg"
    build_package "$pkg"
    if (( release )); then
        # Notarize the installable payload before sealing it inside Setup.app.
        pkgutil --check-signature "$pkg"
        notarize_and_staple "$pkg"
        spctl --assess --type install --verbose "$pkg"
    fi
fi

if [[ "$mode" == installer ]]; then
    printf '%s\n' 'Building the native setup app and disk image.'
    image="$work/$name.dmg"
    build_setup_image "$image"
fi

if (( release )); then
    printf '%s\n' 'Creating the source archive and notarizing the installer.'
    "$cmake" -E tar cf "$work/$source_archive" --format=zip -- \
        BuildMac.sh CMakeLists.txt CMakePresets.json .gitmodules .gitignore LICENSE.txt README.md \
        Source Resources cmake macOS DSPTests/LoudnessControlCLI.cpp \
        JUCE/CMakeLists.txt JUCE/LICENSE.md JUCE/JUCE.spdx.json JUCE/modules JUCE/extras/Build \
        ThirdParty/HarfBuzz/src ThirdParty/HarfBuzz/COPYING
    notarize_and_staple "$image"
    spctl --assess --type open --context context:primary-signature --verbose "$image"
    mv -f "$work/$source_archive" "$build_root/"
    mv -f "$image" "$build_root/"
    printf 'Installer: %s\nSource: %s\n' "$build_root/$name.dmg" "$build_root/$source_archive"
    printf 'Formats-macOS: VST3, AU, AUv3, Standalone'
    if (( sign_aax )); then printf ', AAX'; fi
    printf '\n'
elif [[ "$mode" == installer ]]; then
    mv -f "$image" "$build_root/$name-local.dmg"
    printf 'Local installer: %s\n' "$build_root/$name-local.dmg"
else
    mkdir -p "$build_root/artefacts.noindex"
    export_dir=$(mktemp -d "$build_root/artefacts.noindex/$name.XXXXXX")
    mv "$stage" "$export_dir/bundles"
    printf 'Artefacts: %s\n' "$export_dir/bundles"
    if (( install )); then
        sudo /usr/sbin/installer -pkg "$pkg" -target /
    fi
fi
