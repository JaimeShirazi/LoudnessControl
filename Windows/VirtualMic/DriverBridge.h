#pragma once
#include "Packets.h"

// Time-addressed storage covers larger hardware blocks without adding queue
// latency. A missed deadline produces silence at that time.
struct DriverMicBuffer
{
    KSPIN_LOCK lock;
    ULONGLONG stamps[16384];
    LONG samples[16384];

    void publish(const MicPacket& packet)
    {
        KIRQL irql;
        KeAcquireSpinLock(&lock, &irql);
        for (ULONG i = 0; i < packet.count; ++i)
        {
            const auto frame = packet.firstFrame + i;
            const auto slot = frame % RTL_NUMBER_OF(samples);
            samples[slot] = packet.mono[i];
            stamps[slot] = frame;
        }
        KeReleaseSpinLock(&lock, irql);
    }

    void capture(ULONGLONG frame, BYTE* destination, ULONG frames)
    {
        // Called under the WaveRT position lock at DISPATCH_LEVEL.
        auto* output = reinterpret_cast<LONG*>(destination);
        while (frames > 0)
        {
            const ULONG chunk = min(frames, 128u);
            KeAcquireSpinLockAtDpcLevel(&lock);
            for (ULONG i = 0; i < chunk; ++i, ++frame)
            {
                const auto slot = frame % RTL_NUMBER_OF(samples);
                const LONG sample = stamps[slot] == frame ? samples[slot] : 0;
                *output++ = sample;
                *output++ = sample;
            }
            KeReleaseSpinLockFromDpcLevel(&lock);
            frames -= chunk;
        }
    }
};
