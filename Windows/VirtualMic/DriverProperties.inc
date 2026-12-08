#include "DriverBridge.h"

// SimpleAudioSample permits exactly one live adapter. Reset its nonpaged
// buffer at adapter creation, before any filter interfaces become available.
static DriverMicBuffer micBuffer;
static volatile LONG micPacketFrames;

void InitMicBuffer()
{
    RtlZeroMemory(&micBuffer, sizeof(micBuffer));
    KeInitializeSpinLock(&micBuffer.lock);
    InterlockedExchange(&micPacketFrames, 0);
}

NTSTATUS HandleMicProperty(PPCPROPERTY_REQUEST request)
{
    PAGED_CODE();
    if (request->PropertyItem->Id == 2 && request->Verb == KSPROPERTY_TYPE_GET)
    {
        if (request->ValueSize < sizeof(ULONG)) return STATUS_BUFFER_TOO_SMALL;
        *static_cast<ULONG*>(request->Value) = static_cast<ULONG>(InterlockedCompareExchange(&micPacketFrames, 0, 0));
        request->ValueSize = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if (request->PropertyItem->Id != 1 || request->Verb != KSPROPERTY_TYPE_SET ||
        request->ValueSize != sizeof(MicPacket) || !request->Irp)
        return STATUS_INVALID_PARAMETER;
    auto* process = IoGetRequestorProcess(request->Irp);
    if (!process) return STATUS_ACCESS_DENIED;
    auto token = PsReferencePrimaryToken(process);
    const bool allowed = SeTokenIsAdmin(token) != FALSE;
    PsDereferencePrimaryToken(token);
    if (!allowed) return STATUS_ACCESS_DENIED;

    // PortCls supplies the buffered property value. Bound the iteration count
    // before accessing the PCM array.
    const auto packet = *static_cast<const MicPacket*>(request->Value);
    if (!packet.count || packet.count > RTL_NUMBER_OF(packet.mono)) return STATUS_INVALID_PARAMETER;
    micBuffer.publish(packet);
    request->ValueSize = 0;
    return STATUS_SUCCESS;
}
