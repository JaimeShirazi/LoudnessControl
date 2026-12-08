#include "Session.h"
#include <swdevice.h>
#include <avrt.h>
#include <cfgmgr32.h>
#include <ks.h>
#include <ksmedia.h>
#include <shellapi.h>
#include <vector>

namespace
{
struct Handle
{
    HANDLE h;
    ~Handle() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};
struct Device
{
    HSWDEVICE h {};
    ~Device() { if (h) SwDeviceClose(h); }
};
struct Creation { HANDLE event; HRESULT result = E_PENDING; std::wstring instance; };
void CALLBACK created(HSWDEVICE, HRESULT result, void* context, PCWSTR instance)
{
    auto& status = *static_cast<Creation*>(context);
    status.result = result;
    if (instance) status.instance = instance;
    SetEvent(status.event);
}

HANDLE openWaveFilter(std::wstring& instance)
{
    // The device instance and interface class identify our own capture pin.
    GUID capture { STATICGUIDOF(KSCATEGORY_CAPTURE) };
    ULONG size = 0;
    if (CM_Get_Device_Interface_List_SizeW(&size, &capture, instance.data(), CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || size <= 1)
        return INVALID_HANDLE_VALUE;
    std::vector<wchar_t> names(size);
    if (CM_Get_Device_Interface_ListW(&capture, instance.data(), names.data(), size, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS)
        return INVALID_HANDLE_VALUE;
    return CreateFileW(names.data(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

DWORD run(const std::wstring& token, DWORD parentId)
{
    if (token.size() != 32 || token.find_first_not_of(L"0123456789abcdefABCDEF") != std::wstring::npos)
        return ERROR_INVALID_PARAMETER;
    Handle parent { OpenProcess(SYNCHRONIZE, FALSE, parentId) };
    Handle stop { OpenEventW(SYNCHRONIZE, FALSE, micObject(token,L".stop").c_str()) };
    Handle data { OpenEventW(SYNCHRONIZE, FALSE, micObject(token,L".data").c_str()) };
    Handle ready { OpenEventW(EVENT_MODIFY_STATE, FALSE, micObject(token,L".ready").c_str()) };
    Handle mapping { OpenFileMappingW(FILE_MAP_WRITE, FALSE, micObject(token,L".pcm").c_str()) };
    if (!parent.h || !stop.h || !data.h || !ready.h || !mapping.h) return ERROR_INVALID_HANDLE;
    HANDLE waits[] {parent.h, stop.h, data.h};
    if (WaitForMultipleObjects(2, waits, FALSE, 0) != WAIT_TIMEOUT) return 0;
    auto* shared = static_cast<MicSession*>(MapViewOfFile(mapping.h, FILE_MAP_WRITE, 0, 0, sizeof(MicSession)));
    if (!shared) return GetLastError();
    struct View { void* p; ~View() { UnmapViewOfFile(p); } } view { shared };

    Handle completion { CreateEventW(nullptr, TRUE, FALSE, nullptr) };
    if (!completion.h) return GetLastError();
    Creation status {completion.h};
    Device device; // close and drain callback before its context is destroyed
    SW_DEVICE_CREATE_INFO info {};
    info.cbSize = sizeof(info);
    info.pszInstanceId = L"Microphone";
    info.pszzHardwareIds = L"LoudnessControl\\VirtualMic\0";
    info.CapabilityFlags = SWDeviceCapabilitiesDriverRequired | SWDeviceCapabilitiesSilentInstall;
    info.pszDeviceDescription = L"Loudness Control Microphone";
    HRESULT hr = SwDeviceCreate(L"LoudnessControl", L"HTREE\\ROOT\\0", &info, 0, nullptr,
                                created, &status, &device.h);
    if (FAILED(hr)) return hr;
    HANDLE creationWait[] {parent.h, stop.h, completion.h};
    auto result = WaitForMultipleObjects(3, creationWait, FALSE, 10000);
    if (result < WAIT_OBJECT_0 + 2) return 0;
    if (result != WAIT_OBJECT_0 + 2) return ERROR_TIMEOUT;
    if (FAILED(status.result)) return status.result;
    if (status.instance.empty()) return ERROR_NO_SUCH_DEVICE;
    Handle filter {INVALID_HANDLE_VALUE};
    for (int retry = 0; retry < 100 && filter.h == INVALID_HANDLE_VALUE; ++retry)
    {
        filter.h = openWaveFilter(status.instance);
        if (filter.h == INVALID_HANDLE_VALUE && WaitForMultipleObjects(2, waits, FALSE, 100) != WAIT_TIMEOUT) return 0;
    }
    if (filter.h == INVALID_HANDLE_VALUE) return ERROR_NOT_FOUND;

    DWORD task = 0;
    struct AudioPriority
    {
        HANDLE h;
        ~AudioPriority() { if (h) AvRevertMmThreadCharacteristics(h); }
    } priority { AvSetMmThreadCharacteristicsW(L"Audio", &task) };
    KSPROPERTY property {micPropertySet, 1, KSPROPERTY_TYPE_SET};
    SetEvent(ready.h);
    ULONG read = 0;
    ULONGLONG nextPeriodQuery = 0;
    for (;;)
    {
        result = WaitForMultipleObjects(3, waits, FALSE, 500);
        if (result != WAIT_OBJECT_0 + 2 && result != WAIT_TIMEOUT) return result == WAIT_FAILED ? GetLastError() : 0;
        if (GetTickCount64() >= nextPeriodQuery)
        {
            KSPROPERTY timing {micPropertySet, 2, KSPROPERTY_TYPE_GET};
            ULONG period = 0;
            DWORD returned = 0;
            if (!DeviceIoControl(filter.h, IOCTL_KS_PROPERTY, &timing, sizeof(timing),
                                 &period, sizeof(period), &returned, nullptr)) return GetLastError();
            if (returned != sizeof(period)) return ERROR_INVALID_DATA;
            InterlockedExchange(&shared->capturePacketFrames, static_cast<LONG>(period));
            nextPeriodQuery = GetTickCount64() + 500;
        }
        for (unsigned n = 0; n < micQueueSize; ++n)
        {
            const ULONG end = static_cast<ULONG>(InterlockedCompareExchange(&shared->written, 0, 0));
            if (read == end) break;
            if (end - read > micQueueSize) return ERROR_INVALID_DATA;
            MicPacket packet = shared->packets[read % micQueueSize];
            if (!packet.count || packet.count > ARRAYSIZE(packet.mono)) return ERROR_INVALID_DATA;
            DWORD bytes = 0;
            if (!DeviceIoControl(filter.h, IOCTL_KS_PROPERTY, &property, sizeof(property), &packet,
                                 sizeof(packet), &bytes, nullptr)) return GetLastError();
            InterlockedExchange(&shared->consumed, static_cast<LONG>(++read));
        }
    }
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    DWORD result = ERROR_INVALID_PARAMETER;
    if (args && count == 3) result = run(args[1], wcstoul(args[2], nullptr, 10));
    if (args) LocalFree(args);
    return static_cast<int>(result);
}
