#include "VirtualMicrophone.h"
#if JUCE_WINDOWS
#include "../../Windows/VirtualMic/Session.h"
#include <shellapi.h>
#include <cmath>

namespace
{
juce::Result failure(DWORD code)
{
    wchar_t message[512] {};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
                   message, ARRAYSIZE(message), nullptr);
    return juce::Result::fail(juce::String(message).trim() + " (0x"
                             + juce::String::toHexString(static_cast<juce::int64>(code)) + ")");
}
}

struct VirtualMicrophone::Impl
{
    HANDLE stop {}, data {}, ready {}, mapping {}, owner {};
    MicSession* shared {};
    LARGE_INTEGER frequency {};
    double sourceHz = 0, phase = 0;
    unsigned long long nextFrame = 0;
    float previous = 0;
    ULONG written = 0;

    ~Impl()
    {
        if (stop) SetEvent(stop);
        if (shared) UnmapViewOfFile(shared);
        for (auto h : {owner, mapping, ready, data, stop}) if (h) CloseHandle(h);
    }
};

VirtualMicrophone::VirtualMicrophone() : state(std::make_unique<Impl>()) {}
VirtualMicrophone::~VirtualMicrophone() = default;

juce::Result VirtualMicrophone::start()
{
    auto& s = *state;
    const std::wstring token { juce::Uuid().toString().toWideCharPointer() };
    s.stop = CreateEventW(nullptr, TRUE, FALSE, micObject(token,L".stop").c_str());
    s.ready = CreateEventW(nullptr, TRUE, FALSE, micObject(token,L".ready").c_str());
    s.data = CreateEventW(nullptr, FALSE, FALSE, micObject(token,L".data").c_str());
    s.mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(MicSession), micObject(token,L".pcm").c_str());
    if (!s.stop || !s.ready || !s.data || !s.mapping) return failure(GetLastError());
    s.shared = static_cast<MicSession*>(MapViewOfFile(s.mapping, FILE_MAP_WRITE, 0, 0, sizeof(MicSession)));
    if (!s.shared || !QueryPerformanceFrequency(&s.frequency)) return failure(GetLastError());
    const auto helper = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("LoudnessControlMicHost.exe");
    const std::wstring path { helper.getFullPathName().toWideCharPointer() };
    const auto args = token + L" " + std::to_wstring(GetCurrentProcessId());
    SHELLEXECUTEINFOW request {sizeof(request)};
    request.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    request.lpVerb = L"runas";
    request.lpFile = path.c_str();
    request.lpParameters = args.c_str();
    request.nShow = SW_HIDE;
    if (!ShellExecuteExW(&request)) return failure(GetLastError());
    s.owner = request.hProcess;
    return juce::Result::ok();
}

juce::Result VirtualMicrophone::poll(bool& ready) const
{
    const auto result = WaitForSingleObject(state->owner, 0);
    if (result == WAIT_FAILED) return failure(GetLastError());
    if (result == WAIT_OBJECT_0)
    {
        DWORD code = ERROR_GEN_FAILURE;
        GetExitCodeProcess(state->owner, &code);
        return failure(code);
    }
    ready = WaitForSingleObject(state->ready, 0) == WAIT_OBJECT_0;
    return juce::Result::ok();
}

double VirtualMicrophone::deliveryMilliseconds() const
{
    const LONG frames = InterlockedCompareExchange(&state->shared->capturePacketFrames, 0, 0);
    return 1000.0 * (micLeadFrames + 0.5 * frames) / micRate;
}

void VirtualMicrophone::publish(const juce::AudioBuffer<float>& buffer, double rate) noexcept
{
    const int size = buffer.getNumSamples();
    if (!size || !buffer.getNumChannels() || !(rate >= 8000 && rate <= 384000)) return;
    auto& s = *state;
    LARGE_INTEGER ticks;
    QueryPerformanceCounter(&ticks);
    const double wanted = static_cast<double>(ticks.QuadPart) * micRate / s.frequency.QuadPart + micLeadFrames;
    double error = wanted - static_cast<double>(s.nextFrame);
    if (s.sourceHz != rate || std::abs(error) > juce::jmax(2400.0, size * micRate * 2.0 / rate))
    {
        s.nextFrame = static_cast<unsigned long long>(wanted);
        s.phase = 0;
        s.sourceHz = rate;
        s.previous = buffer.getSample(0, 0);
        error = 0;
    }
    // Gently track hardware-clock drift without shifting a packet for normal callback jitter.
    const double step = rate / micRate / (1.0 + juce::jlimit(-0.002, 0.002, error / (2.0 * micRate)));
    const auto* l = buffer.getReadPointer(0);
    const auto* r = buffer.getReadPointer(buffer.getNumChannels() > 1 ? 1 : 0);
    MicPacket packet {};
    packet.firstFrame = s.nextFrame;
    const auto flush = [&]
    {
        const ULONG read = static_cast<ULONG>(InterlockedCompareExchange(&s.shared->consumed, 0, 0));
        if (s.written - read < micQueueSize)
        {
            s.shared->packets[s.written % micQueueSize] = packet;
            InterlockedExchange(&s.shared->written, static_cast<LONG>(++s.written));
        }
        packet.count = 0;
        packet.firstFrame = s.nextFrame;
    };
    for (int i = 0; i < size; ++i)
    {
        const float sample = 0.5f*l[i] + 0.5f*r[i];
        while (s.phase < 1.0)
        {
            const double x = s.previous + s.phase * (sample - s.previous);
            packet.mono[packet.count++] = std::isfinite(x) ? static_cast<int>(juce::jlimit(-1.0, 1.0, x)*2147483647.0) : 0;
            ++s.nextFrame;
            if (packet.count == ARRAYSIZE(packet.mono)) flush();
            s.phase += step;
        }
        s.phase -= 1.0;
        s.previous = sample;
    }
    if (packet.count) flush();
    SetEvent(s.data);
}
#endif
