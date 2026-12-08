#pragma once

// Fixed wire format shared by the app, device owner and WaveRT miniport.
struct MicPacket
{
    unsigned long long firstFrame; // 48 kHz frame on the QPC timeline
    unsigned int count;
    int mono[256];
};

static constexpr unsigned micRate = 48000;
static constexpr unsigned micLeadFrames = 192; // worker scheduling allowance, 4 ms
static constexpr unsigned micQueueSize = 64;
static constexpr GUID micPropertySet { 0x0ac61088, 0x155a, 0x41cc, { 0xb4,0x98,0x78,0x9d,0x98,0x34,0x86,0x71 } };
