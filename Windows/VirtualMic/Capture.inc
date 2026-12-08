// Copy at most the last DMA revolution after a sleep or long scheduling gap.
    const ULONG bytes = min(ByteDisplacement, m_ulDmaBufferSize);
    const ULONGLONG position = m_ullLinearPosition + ByteDisplacement - bytes;
    ULONG offset = ULONG(position % m_ulDmaBufferSize);
    ULONGLONG frame = micEpoch + position / 8;
    ULONG left = bytes;
    while (left)
    {
        const ULONG count = min(left, m_ulDmaBufferSize - offset);
        micBuffer.capture(frame, m_pDmaBuffer + offset, count / 8);
        frame += count / 8;
        left -= count;
        offset = 0;
    }
