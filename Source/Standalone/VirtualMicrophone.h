#pragma once
#include <JuceHeader.h>

#if JUCE_WINDOWS
// Owned by the standalone editor. Attach/detach under the processor callback lock.
class VirtualMicrophone
{
public:
    VirtualMicrophone();
    ~VirtualMicrophone();
    juce::Result start();
    juce::Result poll(bool& ready) const;
    double deliveryMilliseconds() const;
    void publish(const juce::AudioBuffer<float>&, double sourceRate) noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> state;
};
#endif
