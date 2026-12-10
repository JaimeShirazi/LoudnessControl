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

I designed the plug-in with these situations in mind.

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
| Windows x64 | AAX for Pro Tools | Planned, pending PACE signing |
| macOS (Intel and Apple Silicon) | VST3, AUv2, Standalone with AUv3 | Planned |
| macOS (Intel and Apple Silicon) | AAX for Pro Tools | Planned, pending PACE signing |
| iPadOS 16 or later | Standalone app with AUv3 | Planned for the App Store, with a small one-time price to help cover the annual developer fee |

Retail Pro Tools requires [PACE signing for AAX plug-ins](https://developer.avid.com/aax/). Build and packaging instructions are in the [release runbook](packaging/README.md).

## Supported Languages

Choose **Settings → Language** to change the interface for all instances for this user. **Same as system** follows the system display language and falls back to English.

- English
- 日本語 (Japanese)
- Deutsch (German)
- 简体中文 (Simplified Chinese)
- Français (French)
- Español (Spanish)

## AI Use

This project was my testing grounds for familiarising myself with integrated AI development, and I used LLMs to help write much of the code. However, do not take that to mean the plugin is slop. All of the user interface designs and choices, functionality intricacies, vetting and QA testing was done by myself manually. Everything you see, and everything the plugin achieves for you, was explicitly designed, outlined and iterated on by me (or other contributors).

When contributions are open, AI use is permitted under these conditions.

- Your use of the agent complies with the applicable licences.
- Changes are targeted, functional and easy to review in Git.
- You give the agent explicit, detailed design instructions.
- You verify that the agent's output matches your intentions and test it manually.

## Future Plans

Once the planned platforms are supported, I'd like to explore using the Windows standalone app as a headless virtual microphone. The idea is to select your microphone and let the app run in the background, feeding processed audio to a virtual input for voice calls.

A kernel-mode virtual audio driver would need to meet [Microsoft's driver-signing requirements](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/code-signing-reqs) for public distribution. I'd like to explore a separate, permissively licensed project for a reusable Windows driver that can create and remove virtual audio input and output devices on demand.

I'd also like to keep improving tonal balance, bandwidth extension and other parts of the plug-in based on user feedback. This is why we have the DSP version selector, to let users try new processing while retaining access to earlier versions that are included in the build.
