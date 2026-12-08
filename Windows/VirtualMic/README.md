# Windows standalone virtual microphone

Select the physical microphone in Loudness Control and turn on **Virtual Mic**. Approve the Windows prompt, then select **Loudness Control Microphone** as the input in Discord or as an Audio Input Capture source in OBS. Windows may prefix the name with “Microphone Array.” **Preview** independently monitors the same processed signal on the local output.

The helper owns a handle-scoped Windows software device. Switching the mic off or closing the standalone signals the helper to close that handle. If the app crashes, its process handle signals the same cleanup. Windows then processes the unplug notification. The fixed instance ID lets capture clients remember the device across sessions. Only one standalone instance can publish it at a time.

## Build and stage

Run `Build.ps1` from the repository root. The `Standalone` and `All` formats build the x64 driver alongside the app and helper. `MicDriver` builds only the driver, skipping JUCE and the plugin version prompt. The build uses VS 2022, v143 x64/x86 Spectre libraries, and the matching 26100 SDK and WDK. Python 3 prepares the pinned WaveRT sample, verifies its SHA-256 manifest and preserves incremental build outputs. The first preparation needs the upstream files or a local pinned sample under `build/mic-sample/audio/simpleaudiosample`. [Upstream sample](https://github.com/microsoft/Windows-driver-samples/tree/d65f6bb4041fa74f969e78ce2cfc230a71e824b4/audio/simpleaudiosample)

### First development install

Use a dedicated Windows 11 x64 test installation or VM configured to load test-signed drivers. Enabling Windows test signing is a one-time administrator boot setting and takes effect after a restart. Secure Boot policy can prevent it. Retail deployment requires a Microsoft-trusted driver package. [Windows test-signing instructions](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/the-testsigning-boot-configuration-option) · [Retail signing](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings)

Enable windows test signing like this in an administator command prompt:

```bat
bcdedit /set testsigning on
```

And disable it like this:

```bat
bcdedit /set testsigning off
```

Restart after either command for the effect to take place.

Run the following from an administrator PowerShell under your usual development account on the test machine. The first command creates or reuses a dedicated non-exportable key in that user's certificate store and prints its thumbprint. The two imports explicitly trust the corresponding public certificate on this test machine. Keep using the same account for subsequent builds.

~~~powershell
.\Build.ps1 -Format MicDriver -TestSignMicDriver
$cer = '.\build\cmake\windows\LoudnessControl_artefacts\Release\MicDriver\LoudnessControlMic-development.cer'
Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root
Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher
.\Build.ps1 -Format MicDriver -InstallMicDriver
~~~

### Iterating

Switch Virtual Mic off, run the appropriate command, then enable it again. Windows stages the newly dated/versioned package side by side and chooses the highest-ranked matching driver on device creation. Routine updates with the same signer need no uninstall. [PnPUtil driver updates](https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/pnputil-command-syntax)

~~~powershell
.\Build.ps1 -Format MicDriver -InstallMicDriver   # Driver changes only
.\Build.ps1 -Format Standalone -InstallMicDriver  # Rebuild app/helper as well
~~~

Build-only commands produce the unsigned package under `build/cmake/windows/LoudnessControl_artefacts/<configuration>/MicDriver/Unsigned`. Either signing switch puts the development-signed copy in the sibling `TestSigned` directory. Launch `Standalone/LoudnessControl.exe` under the same configuration and keep `LoudnessControlMicHost.exe` beside it.

Staging leaves the package available after reboot. The helper creates the live device on demand. The Windows software-device API requires elevation to create it, so each enable can prompt for the helper. [Software device creation](https://learn.microsoft.com/en-us/windows/win32/api/swdevice/nf-swdevice-swdevicecreate) · [Handle lifetime](https://learn.microsoft.com/en-us/windows/win32/api/swdevice/nf-swdevice-swdeviceclose)

## Audio and latency

The publisher takes the post-DSP signal before the Preview gain, folds stereo to mono and converts to 48 kHz. The endpoint supplies the same samples on both channels. Timestamped packets travel through a bounded shared-memory queue to the helper and then to the WaveRT capture buffer. Both sides use the Windows performance counter. Missed samples become silence at their scheduled position so a backlog cannot gradually increase the delay.

The displayed estimate adds the input device's reported latency, the processor's reported delay, a 4 ms packet delivery allowance and half the active capture packet duration. The last term represents the average wait for packet completion and becomes available once a capture client starts. The estimate follows the configured path and packet size. Hardware driver reporting, scheduling jitter and additional receiver buffering affect measured sync.

For acceptance on a signed test machine, record the same short click from the physical and virtual microphones in OBS and compare their onset times. Repeat after changing the input buffer size. Also check Preview with the mic on and off, disable during recording, and force-close the standalone with a client capturing. On reopening, confirm the same device can be selected and the old audio is gone.
