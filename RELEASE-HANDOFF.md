# macOS and iPadOS release requirements

Apple packaging and host tests are pending access to a Mac. The existing `macos` and `ipados` CMake presets define the build targets. Preserve the version in `CMakeLists.txt`, bundle ID `com.JaimeShirazi.LoudnessControl`, AUv3 ID `com.JaimeShirazi.LoudnessControl.LoudnessControlAUv3`, and plug-in FourCCs `Jsap` and `LdCt`.

## macOS

- Package a universal installer with Intel and Apple Silicon slices in every executable, plug-in, extension and bundled framework. Keep the AUv3 extension and its frameworks in the standalone app.
- Make VST3, AUv2, the standalone app and optional AAX selectable in Installer. Use stable package IDs and receipts for upgrades. Install to `/Library/Audio/Plug-Ins/VST3`, `/Library/Audio/Plug-Ins/Components`, `/Applications` and `/Library/Application Support/Avid/Audio/Plug-Ins` respectively.
- Sign nested code with Developer ID Application, hardened runtime and timestamps. Keep audio-input access on the standalone app and sandbox the AUv3. Include retail AAX only after PACE signing and verification are available.
- Sign the PKG with Developer ID Installer, notarize it, staple the ticket and verify Gatekeeper accepts it. Store signing credentials in the Mac keychain.
- Test clean install, an upgrade from a subset of formats, preset and session recall, standalone input, AUv2 validation and AUv3 discovery. Test AAX in the intended Pro Tools build. [Apple distribution signing](https://developer.apple.com/documentation/xcode/creating-distribution-signed-code-for-the-mac/) · [Avid AAX](https://developer.avid.com/aax/)
- For desktop update discovery, publish `LoudnessControl-X.Y.Z-macOS-universal.pkg` on the `vX.Y.Z` release. Add `Formats-macOS: VST3, AU, AUv3, Standalone` to its notes, with `AAX` only when included.

## iPadOS

- Use an Apple Developer team and App Store Connect listing with provisioning for the app and AUv3. Archive the standalone containing app for arm64 iPad devices with iPadOS 16 as the deployment minimum. Use an Xcode and SDK version accepted at submission time.
- Verify both bundles have the same marketing version and incrementing build number. Check iPad-only device settings, app icons and microphone permission. Complete store screenshots, privacy details and review notes for standalone input and loading the extension.
- Test the same archive through TestFlight on a real iPad, both standalone and in an AUv3 host. Decide separately whether to make the iPad app available on Apple Silicon Macs. [App Store review guidelines](https://developer.apple.com/app-store/review/guidelines/)

## Distribution notices

- Include the notices from `cmake/Notices.cmake` with each selectable macOS component and in the iPad app. Publish matching source with open-source downloads, including the JUCE revision and build scripts used for that release.
- Confirm the JUCE licensing route and its compatibility with App Store terms before distributing the iPad app. [JUCE 9 licence](https://juce.com/legal/juce-9-licence/) · [GNU AGPLv3](https://www.gnu.org/licenses/agpl-3.0.html)
