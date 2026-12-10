<h1 align="center">
    <img alt="Loudness Control" src="Resources/Branding/logo.svg" width="200">
</h1>

Loudness-based dynamics processor and quick mastering assistant. Multi-platform and open source!

This plugin prioritises ease of use and simplification to get you "good enough" quickly and intuitively. As well as LUFS-based upwards and downwards compression, the plugin offers:
- silence thresholds,
- limiting using a transient-aware transparent algorithm,
- spatial normalisation for center and width consistency,
- tonal normalisation for spectral consistency,
- bandwidth extension features using adaptive rectification and upper harmonic boosting to support weak spectral extremes,
- and several visualisation interfaces for greater understanding of what your audio is doing.

This plugin has several quality-of-life features:
- In-built presets and per-user custom presets
- Easy delta mode to hear the difference the plugin is making
- Extensive automation support
- Automatic update detection and installing
- Per-plugin-instance DSP version setting (so updates to the DSP don't change the way your audio sounds unless you explicitly tell it to)
- Simple GUI mode for better performance and accessibility

This plugin's design was created with some of the following example situations in mind:
- In-progress music producing to preview what the final master might sound like
- Mastering music where turnaround time takes priority over control and intricacies
- A good starting point for musicians first starting out on their sound engineering journey
- Normalising individual instruments or voices that moved around, changed in dynamics a lot, or used multiple takes
- Enhancing individual instruments or voices
- Mixing compilation videos with video clips at different volume levels
- General-purpose one-size-fits-all final online content mastering

## Supported Devices
<table class="tg"><thead>
  <tr>
    <th>Platform</th>
    <th>Extension</th>
    <th>Support</th>
    <th>Note</th>
  </tr>
</thead>
<tbody>
  <tr>
    <td rowspan="3">Windows</td>
    <td>VST3</td>
    <td>Yes</td>
    <td></td>
  </tr>
  <tr>
    <td>Standalone</td>
    <td>Yes</td>
    <td></td>
  </tr>
  <tr>
    <td>AAX</td>
    <td>Planned</td>
    <td>Pending PACE signing certification</td>
  </tr>
  <tr>
    <td rowspan="4">Mac OS</td>
    <td>VST3</td>
    <td>Planned</td>
    <td></td>
  </tr>
  <tr>
    <td>Standalone</td>
    <td>Planned</td>
    <td></td>
  </tr>
  <tr>
    <td>AAX</td>
    <td>Planned</td>
    <td>Pending PACE signing certification</td>
  </tr>
  <tr>
    <td>AUv3</td>
    <td>Planned</td>
    <td></td>
  </tr>
  <tr>
    <td>iPad OS</td>
    <td>AUv3</td>
    <td>Planned</td>
    <td>Will be a small one-time fee to offset the yearly developer fee</td>
  </tr>
</tbody>
</table>

## Supported Languages
- English

## AI Use
This project was my testing grounds to farmiliarise myself with integrated AI development, and as such a large portion of the code in this project was built assisted by LLMs. However, do not take that to mean the plugin is slop. All of the user interface designs and choices, functionality intricacies, vetting and QA testing was done by myself manually. Everything you see, and everything the plugin achieves for you, was explicitly designed, outlined and iterated on by me (or other contributors).

When contribution is allowed, AI use is permitted, but you must ensure:
- you are within your right to utilise the agent to contribute to this project under its licensing requirements,
- the changes made are all targetted, functional in nature and git-friendly,
- your agent is only executing on your explicit and thorough design intention,
- the agent's output has been validated against said intentions and tested manually.

## Future Plans
Once all of the planned platforms are supported, I would like to explore the possibility of running the standalone version of the app on windows as a headless virtual microphone software. This would allow you to easy run the program in the background, select your microphone, and the program would automatically create a temporary virtual microphone streaming your processed microphone input, ideal for voice calls.

Unfortunately, this will be a rather large hurdle, as it requires shipping a basic driver alongside this program. Installing drivers requires that the drivers are signed, which is a highly complicated process, and not feasible for an individual like me. I would like to explore the possibility of using open-source free signing programs to assist in developing a highly-permissive-licensed sister project for a versatille windows audio driver runtime program that can create and destroy virtual audio input/output devices on command, which this project could then utilise to achieve our desired functionality.

I would also like to continue improving the tonal balance and bandwidth extension algorithms, as well as improving other factors of the plugin based on user feedback. This is why I built the DSP version selector, because this plugin is intended to keep getting better over time and make it easy to send those improvements out to users.