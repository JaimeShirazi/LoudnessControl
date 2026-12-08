"""Materialise the pinned Microsoft WaveRT sample and our capture-only changes."""
import argparse
from hashlib import sha256
from pathlib import Path
from urllib.request import urlopen
import shutil
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
REV = "d65f6bb4041fa74f969e78ce2cfc230a71e824b4"
BUILD = HERE.parents[1] / "build"
PROJECT = BUILD / "VirtualMicDriver"
CACHE = BUILD / "VirtualMicUpstream" / REV
parser = argparse.ArgumentParser()
parser.add_argument("--sample", type=Path, help="Local copy of the pinned audio/simpleaudiosample")
args = parser.parse_args()
local_sample = BUILD / "mic-sample/audio/simpleaudiosample"
sample = args.sample or (local_sample if local_sample.is_dir() else CACHE)
BUILD.mkdir(exist_ok=True)
scratch = TemporaryDirectory(dir=BUILD)
OUT = Path(scratch.name)
for line in (HERE / "upstream.sha256").read_text().splitlines():
    digest, name = line.split("  ", 1)
    path = OUT / name
    upstream = sample / name
    if sample != CACHE or upstream.is_file():
        data = upstream.read_bytes()
    else:
        url = f"https://raw.githubusercontent.com/microsoft/Windows-driver-samples/{REV}/audio/simpleaudiosample/{name}"
        with urlopen(url, timeout=30) as response:
            data = response.read()
    if sha256(data).hexdigest() != digest:
        raise ValueError(f"Unexpected upstream contents in {name}")
    if sample == CACHE and not upstream.exists():
        upstream.parent.mkdir(parents=True, exist_ok=True)
        upstream.write_bytes(data)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)

main = OUT / "Source/Main"
shutil.copyfile(HERE / "Microsoft-Sample-LICENSE.txt", OUT / "LICENSE")
filters = OUT / "Source/Filters"
for name in ("DriverBridge.h", "DriverProperties.inc", "Packets.h"):
    shutil.copyfile(HERE / name, main / name)

def edit(path, before, after):
    source = path.read_text(encoding="utf-8-sig")
    if source.count(before) != 1:
        raise ValueError(f"Unexpected source in {path}: {before}")
    path.write_text(source.replace(before, after), encoding="utf-8")

stream = main / "minwavertstream.cpp"
edit(stream, '#include "definitions.h"', '#include <ntifs.h>\n#include "definitions.h"')
edit(stream, '#include "minwavertstream.h"', '#include "minwavertstream.h"\n#include "DriverProperties.inc"')
original = stream.read_text()
begin = original.index("    if (m_bCapture)\n    {\n        ReadRegistrySettings();")
end = original.index("    // Register this stream.", begin)
edit(stream, original[begin:end], "")
begin = original.index("    ULONG bufferOffset", original.index("VOID CMiniportWaveRTStream::WriteBytes"))
end = original.index("\n}", begin)
edit(stream, original[begin:end], (HERE / "Capture.inc").read_text().rstrip())
edit(main / "minwavertstream.h", "    LARGE_INTEGER               m_ullPerformanceCounterFrequency;",
     "    ULONGLONG micEpoch;\n    LARGE_INTEGER               m_ullPerformanceCounterFrequency;")
anchor = "m_ullDmaTimeStamp = KSCONVERT_PERFORMANCE_TIME(m_ullPerformanceCounterFrequency.QuadPart, ullPerfCounterTemp);"
edit(stream, anchor, anchor + "\n            micEpoch = (m_ullDmaTimeStamp * 3 / 625) - m_ullLinearPosition / 8;\n"
     "            InterlockedExchange(&micPacketFrames, m_ulNotificationsPerBuffer ?\n"
     "                m_ulDmaBufferSize / m_pWfExt->Format.nBlockAlign / m_ulNotificationsPerBuffer : 0);")
edit(stream, "case KSSTATE_PAUSE:", "case KSSTATE_PAUSE:\n            InterlockedExchange(&micPacketFrames, 0);")
edit(stream, "case KSSTATE_STOP:", "case KSSTATE_STOP:\n            InterlockedExchange(&micPacketFrames, 0);")
# Advance capture on the same sample clock as the publisher, including after
# a scheduling stall. The sample's millisecond counter loses byte alignment
# if its 32-bit elapsed-time multiplication wraps.
anchor = "    // Increment presentation position even after last buffer is rendered."
edit(stream, anchor, """    if (m_bCapture)
    {
        const ULONGLONG end = static_cast<ULONGLONG>(hnsCurrentTime) * 3 / 625;
        const ULONGLONG start = micEpoch + m_ullLinearPosition / 8;
        ULONGLONG frames = end > start ? end - start : 0;
        const ULONG maximum = MAXULONG / 8;
        if (frames > maximum)
        {
            micEpoch += frames - maximum;
            frames = maximum;
        }
        ByteDisplacement = static_cast<ULONG>(frames * 8);
        m_hnsElapsedTimeCarryForward = 0;
    }

""" + anchor)

common = main / "common.cpp"
edit(common, 'DPF_ENTER(("[CAdapterCommon::Init]"));',
     'DPF_ENTER(("[CAdapterCommon::Init]"));\n    extern void InitMicBuffer();\n    InitMicBuffer();')
adapter = main / "adapter.cpp"
edit(adapter, "ntStatus = InstallAllRenderFilters(DeviceObject, Irp, pAdapterCommon);\n    IF_FAILED_JUMP(ntStatus, Exit);",
     "// Capture-only adapter.")
table = filters / "micarraywavtable.h"
mode = "        STATIC_AUDIO_SIGNALPROCESSINGMODE_RAW,\n        &MicArrayPinSupportedDeviceFormats[0].DataFormat"
edit(table, mode, "\n    },\n    {\n".join(
    mode.replace("MODE_RAW", "MODE_" + name) for name in ("RAW", "DEFAULT", "COMMUNICATIONS")))
edit(table, "#define _SIMPLEAUDIOSAMPLE_MICARRAYWAVTABLE_H_",
     '#define _SIMPLEAUDIOSAMPLE_MICARRAYWAVTABLE_H_\n#include "../Main/Packets.h"\nNTSTATUS HandleMicProperty(PPCPROPERTY_REQUEST);')
anchor = "PropertiesMicArrayWaveFilter[] =\n{"
edit(table, anchor, anchor + """
    { { &micPropertySet, 1, KSPROPERTY_TYPE_SET, HandleMicProperty }, 0, 0, NULL, NULL, NULL, NULL, 0 },
    { { &micPropertySet, 2, KSPROPERTY_TYPE_GET, HandleMicProperty }, 0, 0, NULL, NULL, NULL, NULL, 0 },""")

inf = main / "SimpleAudioSample.inx"
source = inf.read_text()
source = source[:source.index("[SignatureAttributes]")] + source[source.index("[Manufacturer]"):]
source = source[:source.index("; render interfaces: speaker")] + source[source.index("[SIMPLEAUDIOSAMPLE_SA.NT]"):]
source = "\n".join(line for line in source.splitlines() if not (line.startswith("AddInterface") and "Speaker" in line))
source = source.replace(r"ROOT\SimpleAudioSample", r"LoudnessControl\VirtualMic")
source = source.replace("simpleaudiosample.sys", "LoudnessControlMic.sys").replace("SimpleAudioSample.cat", "LoudnessControlMic.cat")
source = source.replace("SimpleAudioSample", "LoudnessControlMic").replace("Virtual Audio Device (WDM) - Simple Audio Sample", "Loudness Control Microphone")
source = source.replace("Internal Microphone Array - Front", "Loudness Control Microphone").replace("TODO-Set-Provider", "Loudness Control").replace("TODO-Set-Manufacturer", "Loudness Control")
source = source.replace("Simple Audio Sample Wave Microphone Array - Front", "Loudness Control Microphone")
source = source.replace("Simple Audio Sample Topology Microphone Array - Front", "Loudness Control Microphone")
# Do not change Windows' default input when the endpoint arrives.
source = source.replace("HKR,EP\\0,%PKEY_AudioEndpoint_Association%,,%KSNODETYPE_ANY%",
    'HKR,EP\\0,%PKEY_AudioEndpoint_Association%,,%KSNODETYPE_ANY%\nHKR,EP\\0,"{F3E80BEF-1723-4FF2-BCC4-7F83DC5E46D4},3",0x00010001,0x00000305')
(main / "LoudnessControlMic.inx").write_text(source + "\n")
inf.unlink()
project = main / "Main.vcxproj"
project.write_text(project.read_text(encoding="utf-8-sig").replace("<TargetName>SimpleAudioSample", "<TargetName>LoudnessControlMic"))
# Preserve object files and WDK dependency tracking on repeat builds.
for path in OUT.rglob("*"):
    if path.is_file():
        dest = PROJECT / path.relative_to(OUT)
        if not dest.is_file() or dest.read_bytes() != path.read_bytes():
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, dest)
scratch.cleanup()
print(PROJECT / "SimpleAudioSample.sln")
