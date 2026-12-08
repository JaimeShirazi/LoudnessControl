#pragma once
#include <windows.h>
#include "Packets.h"
#include <string>

struct MicSession
{
    volatile LONG written, consumed, capturePacketFrames;
    MicPacket packets[micQueueSize];
};

inline std::wstring micObject(const std::wstring& token, const wchar_t* suffix)
{
    return L"Local\\LoudnessControl.Mic." + token + suffix;
}
