// IProcessorModule.h - common interface for framework-agnostic processing modules.
//
// Every module in the IR-loader signal chain (EQ, compressor, gate, ...) implements this
// interface so the plugin can chain them generically after the convolution stage.
//
// Contract:
//  * prepare() and reset() may allocate and are called from a non-realtime context while
//    process() is NOT running (the host guarantees this in prepareToPlay / reset).
//  * process() is realtime-safe: no allocation, no locks, no system calls.
//  * Parameter setters on concrete modules are thread-safe (atomics) and may be called from
//    any thread at any time, including concurrently with process().
#pragma once

#include <array>
#include <cstddef>

namespace consoleeq {

class IProcessorModule {
public:
    virtual ~IProcessorModule() = default;

    /** Allocate/size internal state. Not realtime-safe. */
    virtual void prepare(double sampleRate, int maxBlockSize, int numChannels) = 0;

    /** Clear filter state and snap all parameter smoothers to their targets. */
    virtual void reset() = 0;

    /** In-place processing of numSamples per channel for the prepared channel count. */
    virtual void process(float* const* channels, int numSamples) = 0;

    /** Processing latency introduced by this module (for host latency reporting). */
    virtual int getLatencySamples() const { return 0; }

    /** Human readable module name (no allocation). */
    virtual const char* getName() const = 0;

    /** Click-free whole-module bypass (thread-safe). */
    virtual void setBypassed(bool shouldBypass) = 0;
};

/**
 * Fixed-capacity serial chain of modules. Holds non-owning pointers; no allocation anywhere.
 * Build/modify the chain only while audio is stopped (or guard swaps yourself).
 */
template <std::size_t MaxModules = 8>
class ProcessorChain final : public IProcessorModule {
public:
    bool add(IProcessorModule* module) {
        if (module == nullptr || count_ >= MaxModules) return false;
        modules_[count_++] = module;
        return true;
    }
    void clear() { count_ = 0; }
    std::size_t size() const { return count_; }

    void prepare(double sampleRate, int maxBlockSize, int numChannels) override {
        for (std::size_t i = 0; i < count_; ++i) modules_[i]->prepare(sampleRate, maxBlockSize, numChannels);
    }
    void reset() override {
        for (std::size_t i = 0; i < count_; ++i) modules_[i]->reset();
    }
    void process(float* const* channels, int numSamples) override {
        for (std::size_t i = 0; i < count_; ++i) modules_[i]->process(channels, numSamples);
    }
    int getLatencySamples() const override {
        int total = 0;
        for (std::size_t i = 0; i < count_; ++i) total += modules_[i]->getLatencySamples();
        return total;
    }
    const char* getName() const override { return "ProcessorChain"; }
    void setBypassed(bool b) override {
        for (std::size_t i = 0; i < count_; ++i) modules_[i]->setBypassed(b);
    }

private:
    std::array<IProcessorModule*, MaxModules> modules_{};
    std::size_t count_ = 0;
};

} // namespace consoleeq
