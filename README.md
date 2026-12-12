<h1 align="center">
    <img alt="Loudness Control" src="Resources/Branding/logo.svg">
</h1>

Loudness-based dynamics processor and quick mastering assistant. Multi-platform and open source!

<img alt="Plug-in screenshot" src="Resources/Branding/Screenshot1.png">

This plug-in prioritises ease of use to get you to a "good enough" result quickly and intuitively. Its core features include upward and downward compression toward a LUFS target.

- A silence threshold with a separate gain control for very quiet material
- Peak limiting with separate responses for short transients and sustained peaks
- Spatial balancing that corrects sustained left/right differences and adapts stereo width
- Adaptive tonal balancing
- Optional bandwidth extension that derives bass and treble from the input signal
- Visualisations of loudness, spectral balance and stereo imaging

The plug-in also includes these workflow features.

- Built-in and per-user presets
- Delta mode to hear the difference between the original input and the processed output
- Host automation for plug-in parameters
- Opt-in desktop checks for newer stable releases, with a link to GitHub for manual installation
- A per-instance DSP version setting. Saved sessions recall their selected version when that version is available, and new instances start with the latest DSP
- Simple GUI mode with fewer visual effects

Typical uses include the following.

- Previewing what the final master might sound like during music production
- Mastering music when turnaround time takes priority over fine control
- Giving musicians a starting point as they learn audio engineering
- Levelling individual instruments or voices with variable dynamics, changes in mic position or multiple takes
- Enhancing individual instruments or voices
- Mixing compilation videos with clips at different volume levels
- Quick general-purpose mastering for online content

## Platforms and formats

| Platform | Formats | Release status |
| --- | --- | --- |
| Windows x64 | VST3, Standalone | First prerelease target, with one unsigned installer |
| Windows x64 | AAX for Pro Tools | Included in the installer for Pro Tools developer builds, pending PACE signing for retail use |
| macOS (Intel and Apple Silicon) | VST3, AUv2, Standalone with AUv3 | Planned |
| macOS (Intel and Apple Silicon) | AAX for Pro Tools | Planned, pending PACE signing |
| iPadOS 16 or later | Standalone app with AUv3 | Planned for the App Store, with a small one-time price to help cover the annual developer fee |

Retail Pro Tools requires [PACE signing for AAX plug-ins](https://developer.avid.com/aax/).

On Windows, use [Build.ps1](Build.ps1) to build an installer or [BuildWithoutInstaller.ps1](BuildWithoutInstaller.ps1) to build without one.

### Embedded fonts

Normal builds use the checked-in font subsets. When adding Japanese or Simplified Chinese UI text, regenerate them from the repository root with Python 3.10 or newer and `fonttools==4.63.0` installed in that Python environment.

```sh
python Resources/Fonts/subset_fonts.py
```

The script reads both language columns and the native language names from the UI catalog. Include the updated files in `Resources/Fonts/Subsets` with translation changes. To regenerate automatically during CMake builds, configure with `-DLOUDNESS_REGENERATE_FONT_SUBSETS=ON`. That option writes to the build directory and uses the Python interpreter selected by CMake.

## Licensing

Loudness Control's project code is licensed under the [GNU GPLv3](LICENSE.txt). The pinned JUCE 9 modules use the [GNU AGPLv3](Resources/Licenses/AGPL-3.0.txt) for open-source builds.

## Supported Languages

Choose **Settings → Language** to change the interface for all instances for this user. **Same as system** follows the system display language and falls back to English.

- English
- 日本語 (Japanese)
- Deutsch (German)
- 简体中文 (Simplified Chinese)
- Français (French)
- Español (Spanish)

## AI Use

AI tools assisted with a large amount of backend development. The functional and user experience design and assets, as well as QA, was and will always be led by myself and other human contributors.

When contributions are open, AI use is permitted under these conditions.

- Your use of the agent complies with the applicable licences.
- Changes are targeted, functional and easy to review in Git.
- You give the agent explicit, detailed design instructions.
- You verify that the agent's output matches your intentions and test it manually.