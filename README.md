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
- Optional tonal expansion that derives bass and treble from the input signal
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
| Windows x64 | VST3, Standalone, AAX | Available (prerelease) |
| macOS 13 or later (Intel and Apple Silicon) | VST3, Standalone + AUv2 or AUv3, AAX | Prerelease, unsigned (pending Apple developer program enrollment) |
| iPadOS 16 or later | Standalone app with AUv3 | Planned for the App Store, with a small one-time price to help cover the annual developer fee |

To build the plugin yourself on Windows, run [Build.ps1](Build.ps1). PACE signing requires a PACE signing licence. Building the installer requires Inno Setup.

## Licensing

Loudness Control's project code is licensed under the [GNU GPLv3](LICENSE.txt). The pinned JUCE 9 modules use the [GNU AGPLv3](Resources/Licenses/AGPL-3.0.txt) for open-source builds.

## Languages

Language can be changed through the settings menu. The default is **Same as system**, which tries to match the system display language. 

The following languages are officially supported.

- English

The following languages are machine-translated.

- Deutsch (German)
- Español (Spanish)
- Français (French)
- 日本語 (Japanese)
- 简体中文 (Simplified Chinese)

You don't have to edit code to contribute more languages! Once contributing is opened up for this project, if you know how to make pull requests, see the [translation guide](Resources/Languages/README.md) to contribute improvements or additional languages.

The fonts used by the plugin are automatically stripped to remove unused characters (besides common english ones for changelogs). This is possible because all the text is defined in lang files and can be analysed when building. If introducing a new language with characters that aren't present in any of the [source fonts](Resources/Fonts/), a new font compatible with this project's licensing requirements will need to be added.

## AI Use

AI tools assisted with a large amount of backend development. The functional and user experience design and assets, as well as QA, was and always will be led by myself and other human contributors.

When contributions are open, AI use is permitted under these conditions.

- Your use of the agent complies with the applicable licences.
- Changes are targeted, functional and easy to review in Git.
- You give the agent explicit, detailed design instructions.
- You verify that the agent's output matches your intentions and test it manually.