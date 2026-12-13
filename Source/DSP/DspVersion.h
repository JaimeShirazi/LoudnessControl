#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace loudness::dsp
{
// High byte = major, low byte = minor. Never reuse an ID or reorder the
// existing catalog. Append new versions and add their AudioEngine dispatch.
// 0x0101 is retired. Its processing is now the 0x0100 baseline.
enum class DspVersion : std::uint16_t { none = 0, v1_0 = 0x0100 };
inline constexpr std::array dspVersions { DspVersion::v1_0 };
inline constexpr auto latestDspVersion = dspVersions.back();
inline constexpr auto unversionedDspVersion = DspVersion::v1_0;

constexpr bool supports(DspVersion version) noexcept
{
    for (auto supported : dspVersions)
        if (version == supported) return true;
    return false;
}

constexpr unsigned versionId(DspVersion version) noexcept { return static_cast<unsigned>(version); }

struct DspVersionSelection
{
    DspVersion current = latestDspVersion, previous = DspVersion::none;
    bool operator==(const DspVersionSelection& other) const noexcept
    {
        return current == other.current && previous == other.previous;
    }
};

// One atomic snapshot keeps the dropdown's current and previous version
// consistent even when a host replaces state while the editor is open.
class DspVersionState
{
public:
    DspVersionSelection get() const noexcept { return unpack(value.load(std::memory_order_acquire)); }

    void select(DspVersion version) noexcept
    {
        if (!supports(version)) return;
        auto current = value.load(std::memory_order_relaxed);
        for (;;)
        {
            const auto old = unpack(current).current;
            if (old == version || value.compare_exchange_weak(current, pack(version, old),
                std::memory_order_acq_rel, std::memory_order_relaxed)) return;
        }
    }

    void restore(DspVersion version) noexcept
    {
        value.store(pack(supports(version) ? version : latestDspVersion, DspVersion::none),
                    std::memory_order_release);
    }

private:
    static constexpr std::uint32_t pack(DspVersion current, DspVersion previous) noexcept
    {
        return versionId(current) | (static_cast<std::uint32_t>(versionId(previous)) << 16);
    }

    static constexpr DspVersionSelection unpack(std::uint32_t value) noexcept
    {
        return { static_cast<DspVersion>(value & 0xffff), static_cast<DspVersion>(value >> 16) };
    }

    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    std::atomic<std::uint32_t> value { pack(latestDspVersion, DspVersion::none) };
};
}
