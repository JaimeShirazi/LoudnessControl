# Release runbook

The first release is a Windows x64 prerelease with VST3 and Standalone. The later desktop release can add signed Windows formats and a universal macOS PKG. The iPad release is a separate App Store upload of the Standalone app with its embedded AUv3. Run the commands from the repository root. Each run prints its output directory under `build/release/` and records the commit, recursive submodule revisions and tool versions in `build.log`.

## First Windows prerelease

1. **Make the project page public.** Review the repository and its history for private material, credentials, test audio and third-party assets before changing visibility. The release checker uses unauthenticated GitHub Releases under `JaimeShirazi/LoudnessControl`, so the release repository must be public. If you use a separate public project/release repository, update both production URLs in `Source/UI/ReleaseUpdates.cpp` before building. Give the public page basic installation, support and privacy information. [GitHub repository visibility](https://docs.github.com/en/repositories/managing-your-repositorys-settings-and-features/managing-repository-settings/setting-repository-visibility)

2. **Prepare the tag and source.** Confirm you are using the GPLv3 project and AGPLv3 JUCE route for this release. Add the full AGPLv3 text and the exact corresponding-source download location to `packaging/Additional-Notices.txt` before tagging. GitHub’s automatic source ZIP omits JUCE. See the corresponding-source commands below. Commit the release changes and marketing version, then push your branch and matching tag. The commands use `project(... VERSION 0.1.1 ...)` as the example.

   ```powershell
   $version = '0.1.1'
   $tag = "v$version"
   git submodule update --init --recursive
   git status --short
   git push
   git tag -a $tag -m "Loudness Control $version"
   git push origin "refs/tags/$tag"
   ```

3. **Get the unsigned installer.** Wait for **Prepare Windows release** in Actions. Download `windows-preview-v0.1.1-WithoutAAX-1` from the successful run, using the actual version and run attempt. It contains `LoudnessControl-0.1.1-Windows-x64.exe`, its `.sha256` file and the build log. The workflow creates a draft marked **pre-release** for a new tag. For an equivalent local build, install Visual Studio 2022 C++ tools, CMake and Inno Setup 6, then run the following commands.

   ```powershell
   git switch --detach $tag
   git submodule update --init --recursive
   ./packaging/windows/Release-Windows.ps1 -Mode Preview
   ```

   CMake builds only VST3 and Standalone. The installer and its payloads use no code signing credentials. Inno Setup asks for elevation to write to the system VST3 folder. Windows may show an unsigned publisher or SmartScreen warning.

4. **Test the exact EXE from the release candidate.** Verify SHA-256, then on a clean x64 Windows machine exercise both choices individually and together, default and custom paths, Standalone launch, DAW rescan and project recall, and uninstall. If you have an older build, upgrade a partial install and confirm the installed choices and paths are preserved. Test locked DAW files and Smart App Control enforcement. Verify the latter separately for Setup, Standalone and VST3 loading in the DAW. [Microsoft Smart App Control testing](https://learn.microsoft.com/en-us/windows/apps/develop/smart-app-control/test-your-app-with-smart-app-control)

5. **Test both update outcomes.** Check the production build against the public production repo with no stable release or only an equal/older stable release. A pre-release should leave the update arrow hidden. Follow the separate test procedure below for the positive case before publicising the preview.

6. **Upload and publish the pre-release.** Start the draft notes with two or three plain-text `- ` bullets, then add `Formats-Windows: VST3, Standalone`. Say that the Windows EXE is unsigned. Upload the exact tested installer, its checksum and the corresponding-source asset to the draft. Use PowerShell from the directory holding those files.

   ```powershell
   $version = '0.1.1'
   $tag = "v$version"
   $repo = 'JaimeShirazi/LoudnessControl'
   $installer = "LoudnessControl-$version-Windows-x64.exe"
   gh release upload $tag $installer "$installer.sha256" "LoudnessControl-$version-source.zip" --repo $repo
   gh release view $tag --json isDraft,isPrerelease,assets --repo $repo
   gh release edit $tag --draft=false --prerelease --latest=false --repo $repo
   ```

   Confirm the three assets and their names before the `gh release edit` step. Link to the specific pre-release from the public page. A pre-release is visible for manual download and skipped by the production updater. [GitHub latest-release endpoint](https://docs.github.com/en/rest/releases/releases#get-the-latest-release)

### Prepare the corresponding-source ZIP

Start with the release tag and its initialized JUCE checkout. The example excludes test WAVs and the unused AAX SDK. Review the archive and omit any other unrelated material you lack rights to redistribute. The pinned JUCE tree currently has no nested submodules. Include any required pins if that changes.

```powershell
$version = '0.1.1'
$tag = "v$version"
$work = Join-Path (Get-Location).Path "build/release/source-$tag"
New-Item -ItemType Directory -Path $work -ErrorAction Stop | Out-Null
$juceRevision = ((git ls-tree $tag -- JUCE) -split '\s+')[2]
git archive --format=zip --output="$work/project.zip" $tag -- . ':(exclude,glob)DSPTests/**/*.wav'
git -C JUCE archive --format=zip --output="$work/juce.zip" $juceRevision -- . ':(exclude,glob)modules/juce_audio_plugin_client/AAX/SDK/**'
Expand-Archive "$work/project.zip" "$work/tree"
Expand-Archive "$work/juce.zip" "$work/tree/JUCE"
tar.exe -a -cf "$work/LoudnessControl-$version-source.zip" -C "$work/tree" .
```

Build from this archive with `cmake --preset windows '-DLOUDNESS_FORMATS=VST3;Standalone'` and `cmake --build --preset windows-release --target LoudnessControl_VST3 LoudnessControl_Standalone`. The release script itself uses the Git checkout to verify provenance.

### Test an available update before the first stable release

Use two versioned builds, for example a local test tag `v0.1.0` for the older code and the intended `v0.1.1` preview for the newer build. Both tags must include the preview tooling. Use a separate public GitHub repository such as `JaimeShirazi/LoudnessControl-update-test`, clearly labelled as a test repository. Upload a copy of the **newer** preview EXE to a release there under its exact tag and filename. Use two plain-text bullets and `Formats-Windows: VST3, Standalone` in the notes.

1. Keep the fixture release marked pre-release. Build and install the **older** version from its clean checkout using a test-only Smoke installer.

   ```powershell
   git switch --detach v0.1.0
   git submodule update --init --recursive
   ./packaging/windows/Release-Windows.ps1 -Mode Smoke -UpdateTestRepository 'JaimeShirazi/LoudnessControl-update-test'
   ```

2. Open the older Standalone or VST3 editor and run **Settings → Check now**. Expect no update while the fixture is a pre-release. Close all its editors. Make the fixture a stable release marked **Latest** in the **test** repo. For a fresh automatic check, remove the test repo’s `update-cache.json` under `%APPDATA%\LoudnessControl\UpdateTests\JaimeShirazi\LoudnessControl-update-test` while the editors are closed. Keep the consent file if automatic checks were already enabled. Open the older editor and enable automatic checks if prompted. Confirm the amber arrow, version and notes, and verify that **Update** opens the exact test release in the browser. Repeat **Check now** in Standalone and a DAW, and try an offline check. Test-only preferences and cache live in the test repo’s subfolder.

3. Keep the `-SMOKE` EXE local. The public Windows preview points at the production repo. When you are ready to offer an update to existing preview users, publish a **higher** version as stable with the exact installer filename and format metadata. The updater compares version numbers, so marking the installed preview’s own tag stable will leave its arrow hidden.

## Branding assets

Put the square icon in `Resources/Branding/icon.svg` and the wordmark in `Resources/Branding/logo.svg`. After editing them, run `powershell -File Resources/Branding/Export-Branding.ps1` with ImageMagick and its librsvg renderer available, then commit the updated SVGs, PNGs and ICO together. Builds use those exports directly.

JUCE applies the icon to the Windows and macOS builds and generates the default iPad app icon from an opaque PNG. Windows Setup uses the custom icon and dark wizard with the wordmark in its header. The macOS PKG uses a branded sidebar in both appearances and Finder uses the standard package icon.

## One-time setup

- **Distribution rights.** Confirm your licensing route for the pinned JUCE 9 revision, Avid SDK redistribution, fonts and other third-party code, contributor rights, and compatibility with the App Store terms. The scripts bundle the GPLv3 text, pinned JUCE and dependency notices, and font terms. Add any required terms and corresponding-source information to `packaging/Additional-Notices.txt` before tagging, including the full AGPLv3 text if you use that JUCE licensing route. Prepare the exact corresponding source and build instructions where required. A GitHub-generated tag archive omits the JUCE submodule contents. [JUCE licence](https://juce.com/legal/juce-9-licence/) · [GPLv3](https://www.gnu.org/licenses/gpl-3.0.html) · [AGPLv3](https://www.gnu.org/licenses/agpl-3.0.html) · [App Review Guidelines](https://developer.apple.com/app-store/review/guidelines/)
- **AAX.** Register the existing product identity with Avid, accept the SDK terms and obtain PACE tools and a provisioned physical iLok 2 or later. Create local signing and verification adapters using the issued PACE procedure. Keep the scripts, credentials and tools outside the checkout. An adapter takes the absolute staged `.aaxplugin` path. The signing adapter applies the complete PACE and platform signing sequence to that bundle in place. The verification adapter checks the final PACE signature and exits nonzero on failure. Use the reduced profile while these gates are pending. [Avid AAX programme](https://developer.avid.com/aax/)
- **Windows signing for future releases.** Install the Windows SDK with SignTool and obtain a publicly trusted Authenticode signing identity or service and its RFC 3161 timestamp URL when you are ready to sign. CI verifies and pins Inno Setup 6.6.1. [Inno Setup releases](https://github.com/jrsoftware/issrc/releases/tag/is-6_6_1) · [Inno Setup licensing](https://jrsoftware.org/isinfo.php)
- **macOS.** Install CMake and Xcode and import **Developer ID Application** and **Developer ID Installer** certificates with private keys. Store the notarization credentials with `xcrun notarytool store-credentials LoudnessControl` and set the profile name in the command below. [Apple distribution signing](https://developer.apple.com/documentation/xcode/creating-distribution-signed-code-for-the-mac/) · [Notarization](https://developer.apple.com/documentation/security/customizing-the-notarization-workflow/)
- **iPad.** Enrol in the Apple Developer Program. Register `com.JaimeShirazi.LoudnessControl` and `com.JaimeShirazi.LoudnessControl.LoudnessControlAUv3`. Configure the same team and automatic provisioning for both. Commit an `AppIcon.appiconset` in an `.xcassets` catalog for the app. Create the listing, privacy disclosures and privacy policy URL, screenshots, and review notes covering microphone input and how to load the AUv3 in a host. Decide separately whether the iPad app should be available on Apple Silicon Macs. Use an accepted Xcode/SDK for uploads and retain the iOS 16 deployment minimum. [Apple enrollment](https://developer.apple.com/help/account/membership/program-enrollment/) · [Current SDK requirements](https://developer.apple.com/support/upcoming-requirements/) · [Upload builds](https://developer.apple.com/help/app-store-connect/manage-builds/upload-builds)
- **GitHub.** Protect `v*` tags and authenticate `gh` on the machine used for upload. Tag pushes build the unsigned Windows preview. For a future AAX build, manually dispatch **Prepare Windows release** on the desired tag with `profile=Full` to stage the payload for local signing.

### SignPath option

Ask the Foundation to decide eligibility before relying on its service. Disclose JUCE’s dual licensing, the AAX SDK and the local PACE transformation. Ask whether an AAX-free profile qualifies. Check the existing-release and reputation requirements, MFA, protected tags, release approval, file metadata, and public signing and privacy policies. If accepted, agree the inner PE and outer installer signing stages and use the provider’s GitHub integration to submit the exact approved workflow artifact ID and retrieve the signed output. A local build uploaded to CI lacks that trusted origin. The checked-in workflow records the artifact ID and digest for handoff. [Foundation terms](https://signpath.org/terms) · [GitHub trusted-build integration](https://docs.signpath.io/trusted-build-systems/github)

## 1. Tag the source

Bump `project(LoudnessControl VERSION ...)` in `CMakeLists.txt`, commit all intended release inputs, and push the branch normally. Replace `0.1.1` with that exact version. These commands require a clean checkout, including submodules.

```sh
git submodule update --init --recursive
git tag -a v0.1.1 -m 'Loudness Control 0.1.1'
git push origin refs/tags/v0.1.1
```

The workflow builds the unsigned Windows preview and creates or reuses the draft. For the full signed Windows path, dispatch the workflow with `profile=Full`. Keep the artifact ID, workflow run ID and SHA-256 digest with your release record. Check out that tag and initialise its pinned submodules on both signing machines. Keep machine settings outside tracked files. The normal developer presets and `Build.ps1` remain available.

## 2. Finish a future signed Windows x64 installer

For a signed build, set paths to your local PowerShell adapters. Each is called with one positional path, must sign or verify in place and must exit nonzero on failure. Use SHA-256 for the signature and RFC 3161 timestamp. For example, the general Authenticode adapter can call `signtool sign /sha1 <certificate-thumbprint> /fd SHA256 /tr <timestamp-URL> /td SHA256 <target>` and propagate its exit code. The AAX adapter owns the combined Authenticode and PACE sequence under the issued instructions. The release script verifies the final PEs, installer and Inno-signed uninstaller with SignTool.

```powershell
$env:LC_WINDOWS_ISCC = 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe'
$env:LC_WINDOWS_SIGNTOOL = (Get-Command signtool.exe).Source
$env:LC_WINDOWS_SIGN = 'C:\local-signing\Sign-Authenticode.ps1'
$env:LC_WINDOWS_PACE_SIGN = 'C:\local-signing\Sign-AAX.ps1'
$env:LC_WINDOWS_PACE_VERIFY = 'C:\local-signing\Verify-AAX.ps1'

# Download the stage from the selected workflow run once, using the artifact name in that run.
gh run download <run-id> -n windows-stage-v0.1.1-Full-1 -D build/release/handoff-v0.1.1
./packaging/windows/Release-Windows.ps1 -Mode Release -Profile Full -StageDirectory build/release/handoff-v0.1.1/stage

# Local alternatives. Choose the command for your profile.
./packaging/windows/Release-Windows.ps1 -Mode Release -Profile Full
./packaging/windows/Release-Windows.ps1 -Mode Release -Profile WithoutAAX
./packaging/windows/Release-Windows.ps1 -Mode Smoke -Profile WithoutAAX
```

Use a fresh download directory for each artifact. The finishing step checks the tag, commit, submodule revisions, profile and inventory hashes before signing its own copy. If your backend can only sign the outer installer after compilation, set `LC_WINDOWS_SIGN_OUTER_ONLY=1` and record that the embedded uninstaller is unsigned for that release. The installer remembers choices and destinations. Unchecking an installed format skips that format during the patch. To remove it, use Apps & Features to uninstall, then reinstall the desired subset. Close all hosts before a patch or uninstall.

## 3. Finish the universal macOS installer

```sh
export LC_MAC_APPLICATION_ID='Developer ID Application: Publisher (TEAMID)'
export LC_MAC_INSTALLER_ID='Developer ID Installer: Publisher (TEAMID)'
export LC_MAC_NOTARY_PROFILE='LoudnessControl'
export LC_MAC_PACE_SIGN="$HOME/local-signing/sign-aax"
export LC_MAC_PACE_VERIFY="$HOME/local-signing/verify-aax"

bash packaging/apple/Release-macOS.sh release
# Alternatives when AAX signing is pending or for private testing.
bash packaging/apple/Release-macOS.sh release --without-aax
bash packaging/apple/Release-macOS.sh smoke
```

The AAX adapters must be executable and sign or verify the staged bundle in place. The script checks both CPU slices, verifies final signatures, signs the product PKG, requires Apple notarization to return `Accepted`, staples and validates the ticket, then checks the PKG with `pkgutil` and `spctl`. Signed builds place the final PKG beside its SHA-256 file. Copy the log and notarization JSON to the release record. Smoke packages are for local Installer and host tests. Open the installed Standalone app once to register AUv3. The Mac App Store has no separate SKU for this release.

## 4. Archive and submit the iPad app

```sh
export LC_APPLE_TEAM='TEAMID'
bash packaging/apple/Release-iPadOS.sh release 1
# Private unsigned archive check.
bash packaging/apple/Release-iPadOS.sh smoke 1
```

Use a fresh, increasing build number for every upload. Set `LC_IPADOS_ASSETS` to a tracked asset catalog containing `AppIcon.appiconset` if you want to override the default icon. The script lists the generated schemes and archives the containing app for a generic iOS device. It checks the archived app and AUv3 IDs, marketing and build versions, iPad device family, iOS 16 minimum and arm64 executables. Open the printed `.xcarchive` in Organizer. Choose **Distribute App → App Store Connect → Upload**, run TestFlight on a real iPad in standalone mode and in an AUv3 host, then submit that same build for review.

## 5. Verify the desktop draft and publish

1. Start the draft body with two or three short, plain-text `- ` bullets. Add these format lines near the top. Delete `AAX` independently from each line if that installer excludes it. Both metadata lines use the exact format tokens shown here.

   ```text
   - First user-facing change.
   - Second user-facing change.

   Formats-Windows: VST3, Standalone, AAX
   Formats-macOS: VST3, AU, AAX, Standalone, AUv3
   ```

2. Upload the verified outputs to that draft. The examples assume the signed EXE and PKG have been copied to one directory. Upload the approved corresponding-source asset if required. Assemble it from the tagged tree plus the exact recursive Git submodule snapshots under their original paths, with the build and packaging scripts. Review the archive for redistribution rights and private credentials before upload. Retain the SHA-256 values from the signing runs for comparison.

   ```sh
   version=0.1.1
   tag="v$version"
   gh release view "$tag" --json isDraft,isPrerelease,assets
   gh release upload "$tag" "LoudnessControl-$version-Windows-x64.exe" "LoudnessControl-$version-macOS-universal.pkg"
   gh release view "$tag" --json isDraft,isPrerelease,assets --jq '.assets[] | [.name, .digest] | @tsv'
   ```

3. Confirm both expected names appear exactly once and their uploaded digests match the local SHA-256 files. If a digest is unavailable, download the draft assets and compare locally. Recheck `signtool verify /pa /v /tw` for the Windows EXE and `xcrun stapler validate`, `pkgutil --check-signature` and `spctl --assess --type install` for the Mac PKG. Complete the acceptance checks below. Keep failed or partial releases in draft and resume the remaining steps. When both installers and any required source are ready, run `gh release edit "$tag" --draft=false --latest` or publish the draft as latest in GitHub. The iPad review timeline is independent.

## Acceptance checklist

- **Windows:** Clean x64 Windows VM, per-component install, custom VST3 and standalone folders, subset and path-change upgrades, locked-host close/retry, uninstall, and preset/session preservation. Verify runtime dependencies on the clean machine before introducing a redistributable. Confirm DAW rescan and project recall. Verify the installed uninstaller signature when Inno signing is enabled.
- **macOS:** Clean install and partial patch using Installer **Customize**, including receipt-based defaults. Test in native Intel and Apple Silicon hosts. Run `auval -v aufx LdCt Jsap`, open the containing app and verify AUv3 discovery, and check project recall. Test each shipped AAX in retail Pro Tools on the corresponding desktop OS.
- **Updates:** Start with a fresh profile and exercise opt-in, opt-out, and Settings **Check now**. Confirm the amber arrow and exact release page for a newer stable release, and silence for the same version, older tags, prereleases, missing platform assets or an AAX-free package in Pro Tools. Test offline manual feedback, two simultaneous editors and closing both editors during a request. Test a narrow editor with Legacy Mode and confirm macOS AUv3 uses the containing app for checks. The iPad targets omit the desktop checker.
- **iPad:** Verify the TestFlight app on a real iPad, input permission and audio, AUv3 discovery and recall in a host, and iPad-only availability before submitting. Record tested platform and tool versions and any unresolved licensing or credential gates with the release notes.
