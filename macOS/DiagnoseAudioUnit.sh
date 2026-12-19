#!/bin/bash
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: macOS/DiagnoseAudioUnit.sh [--auv2-component COMPONENT | --auv3-app APP] [--hold]

With no arguments, validate the installed Loudness Control Audio Unit and request its custom view.
--auv2-component COMPONENT  Probe a built AUv2 under a separate user-local component identity.
--auv3-app APP   Probe a temporary copy of a built Standalone app with an embedded AUv3.
--hold           Wait for Enter after the probe so you can open the effect in a DAW, then print its editor logs.
EOF
}

source_app=''
source_component=''
hold=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --auv3-app) [[ $# -ge 2 ]] || { usage >&2; exit 2; }; source_app="$2"; shift ;;
        --auv2-component) [[ $# -ge 2 ]] || { usage >&2; exit 2; }; source_component="$2"; shift ;;
        --hold) hold=1 ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
    shift
done
[[ "$(uname -s)" == Darwin && "$EUID" != 0 ]] || { printf '%s\n' 'Run as your normal macOS user.' >&2; exit 2; }
[[ -z "$source_app" || -z "$source_component" ]] || { usage >&2; exit 2; }
if (( hold )) && [[ ! -t 0 ]]; then printf '%s\n' '--hold requires a terminal.' >&2; exit 2; fi

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
scratch=$(mktemp -d "${TMPDIR:-/tmp}/loudness-au.XXXXXX")
app=''
extension=''
component=''
subtype=LdCt
extension_id=com.JaimeShirazi.LoudnessControl.LoudnessControlAUv3
lsregister=/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
cleanup() {
    if [[ -n "$extension" ]]; then /usr/bin/pluginkit -r "$extension" >/dev/null 2>&1 || true; fi
    if [[ -n "$app" ]]; then "$lsregister" -u "$app" >/dev/null 2>&1 || true; fi
    if [[ -n "$component" ]]; then rm -rf -- "$component"; fi
    rm -rf -- "$scratch"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

if [[ -n "$source_component" ]]; then subtype=LcV8; elif [[ -n "$source_app" ]]; then subtype=LcV9; fi
if [[ "$subtype" != LdCt ]]; then
    if /usr/bin/auval -l | /usr/bin/awk -v subtype="$subtype" '$1 == "aufx" && $2 == subtype && $3 == "Jsap" { found = 1 } END { exit !found }'; then
        printf '%s\n' 'The temporary Audio Unit probe is already registered.' >&2
        exit 1
    fi
fi

if [[ -n "$source_component" ]]; then
    test -d "$source_component" || { printf '%s\n' 'Choose a built AUv2 component.' >&2; exit 2; }
    probe_component="$scratch/Loudness Control AUv2 Probe.component"
    ditto "$source_component" "$probe_component"
    /usr/libexec/PlistBuddy -c 'Set :CFBundleIdentifier com.JaimeShirazi.LoudnessControl.ViewProbe.AUv2' \
        -c "Set :AudioComponents:0:subtype $subtype" \
        -c 'Set :AudioComponents:0:name Jaime Shirazi: Loudness Control AUv2 Probe' "$probe_component/Contents/Info.plist"
    codesign --force --sign - "$probe_component"
    directory="$HOME/Library/Audio/Plug-Ins/Components"
    mkdir -p "$directory"
    candidate="$directory/${probe_component##*/}"
    mkdir "$candidate" || { printf '%s\n' 'The AUv2 probe path is already in use.' >&2; exit 1; }
    component="$candidate"
    ditto "$probe_component" "$component"
elif [[ -n "$source_app" ]]; then
    app="$scratch/Loudness Control AUv3 Probe.app"
    extension="$app/Contents/PlugIns/Loudness Control.appex"
    app_id=com.JaimeShirazi.LoudnessControl.ViewProbe
    extension_id="$app_id.AUv3"
    ditto "$source_app" "$app"
    test -d "$extension" || { printf '%s\n' 'Choose a built Standalone app with the AUv3 extension.' >&2; exit 2; }
    entitlements="$scratch/extension.entitlements"
    codesign -d --xml --entitlements - "$extension" > "$entitlements" 2>/dev/null || true
    if ! /usr/libexec/PlistBuddy -c 'Print :com.apple.security.app-sandbox' "$entitlements" >/dev/null 2>&1; then
        # Xcode's staged product can be unsigned. BuildMac applies this AUv3 entitlement before packaging.
        /usr/bin/plutil -create xml1 "$entitlements"
        /usr/libexec/PlistBuddy -c 'Add :com.apple.security.app-sandbox bool true' "$entitlements"
    fi
    /usr/libexec/PlistBuddy -c "Set :CFBundleIdentifier $app_id" "$app/Contents/Info.plist"
    plist="$extension/Contents/Info.plist"
    components=:NSExtension:NSExtensionAttributes:AudioComponents:0
    /usr/libexec/PlistBuddy -c "Set :CFBundleIdentifier $extension_id" \
        -c "Set $components:subtype $subtype" \
        -c "Set $components:name Jaime Shirazi: Loudness Control AUv3 Probe" "$plist"
    codesign --force --sign - "$app/Contents/Frameworks/LoudnessControl_AUv3_Framework.framework"
    codesign --force --sign - --entitlements "$entitlements" "$extension"
    codesign --force --sign - --entitlements "$script_dir/Standalone.entitlements" "$app"
    "$lsregister" -f "$app"
    /usr/bin/pluginkit -a "$extension"
fi

start=$(date '+%Y-%m-%d %H:%M:%S')
sw_vers
if [[ -z "$source_component" ]]; then /usr/bin/pluginkit -m -v -i "$extension_id"; fi
list_option=-al
validation_args=(-v aufx "$subtype" Jsap -qp)
if [[ -n "$source_app" ]]; then
    # The installed and temporary AUv3 contain the same Objective-C factory class. Keep them in separate processes.
    list_option=-l
    validation_args+=(-oop)
fi
for attempt in 1 2 3 4 5; do
    if registration=$(/usr/bin/auval "$list_option" | /usr/bin/awk -v subtype="$subtype" \
        '$1 == "aufx" && $2 == subtype && $3 == "Jsap" { found = 1; print } END { exit !found }'); then
        printf '%s\n' "$registration"
        break
    fi
    if (( attempt < 5 )); then sleep 1; fi
done
xcrun swiftc -suppress-warnings "$script_dir/AudioUnitProbe.swift" -o "$scratch/probe"
validation=0
/usr/bin/auval "${validation_args[@]}" > "$scratch/auval.log" 2>&1 || validation=$?
if (( validation )); then cat "$scratch/auval.log"; else tail -n 3 "$scratch/auval.log"; fi
view=0
"$scratch/probe" "$subtype" || view=$?

if (( hold )); then
    printf '\n%s\n' 'Open the effect editor in your DAW, then press Enter to finish and collect its logs.'
    read -r _ || true
    /usr/bin/log show --start "$start" --style compact \
        --predicate '(subsystem == "com.JaimeShirazi.LoudnessControl" AND category == "AudioUnitEditor") OR ((process == "GarageBand" OR process BEGINSWITH "Audacity" OR process BEGINSWITH "AUHostingService") AND (eventMessage CONTAINS "LoudnessControl" OR eventMessage CONTAINS "Loudness Control"))'
fi

if (( validation || view )); then exit 1; fi
