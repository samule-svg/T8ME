#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"

class T8meProcessor final : public juce::AudioProcessor
{
public:
    T8meProcessor();
    ~T8meProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    // The host's bypass is routed to our own latency-aligned, click-free bypass
    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return t8me::TimeReader::kHistorySeconds; } // it can replay the past

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- curves (message thread; the audio thread picks a change up at its next block)
    t8me::Curve getCurve (int deck, int slot) const;
    void setCurve (int deck, int slot, const t8me::Curve&);
    bool isCurveEdited (int deck, int slot) const;

    juce::AudioProcessorValueTreeState apvts;
    t8me::EngineMeters& getMeters() noexcept { return engine.getMeters(); }
    std::atomic<int> uiPage { 0 }; // 0 = Time, 1 = Volume, 2 = Perform. Saved with the project.

private:
    t8me::TimeVolumeEngine engine;
    t8me::params::ParameterReader reader;
    int currentProgram = 0;

    mutable juce::SpinLock curveLock;
    t8me::CurveBank curves;
    std::atomic<bool> curvesChanged { true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (T8meProcessor)
};
