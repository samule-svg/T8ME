#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace P = t8me::params;

T8meProcessor::T8meProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "T8meState", P::createLayout()),
      reader (apvts)
{
}

void T8meProcessor::prepareToPlay (double sampleRate, int)
{
    // Load the current values first, so nothing fades in from the defaults
    engine.setSettings (reader.read());
    {
        const juce::SpinLock::ScopedLockType lock (curveLock);
        engine.setCurves (curves);
        curvesChanged.store (false);
    }
    engine.prepare (sampleRate);
    setLatencySamples (t8me::TimeVolumeEngine::getLatency()); // FL Studio uses this for plugin delay compensation
}

void T8meProcessor::reset() { engine.reset(); }

bool T8meProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
}

juce::AudioProcessorParameter* T8meProcessor::getBypassParameter() const { return apvts.getParameter (P::bypass); }

void T8meProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());
    if (buffer.getNumChannels() < 2 || buffer.getNumSamples() == 0)
        return;

    if (curvesChanged.load())
    {
        // Never waits: if the editor is writing right now, the change arrives one block later
        const juce::SpinLock::ScopedTryLockType lock (curveLock);
        if (lock.isLocked())
        {
            engine.setCurves (curves);
            curvesChanged.store (false);
        }
    }

    t8me::Transport t;
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
        {
            t.playing = pos->getIsPlaying();
            if (const auto bpm = pos->getBpm(); bpm.hasValue() && *bpm > 0.0)
                t.bpm = *bpm;
            if (const auto ppq = pos->getPpqPosition())
            {
                t.beat = *ppq;
                t.hasPosition = true;
            }
        }

    engine.setSettings (reader.read());
    engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples(), t);
}

//==============================================================================
int T8meProcessor::getNumPrograms() { return (int) P::factoryPresets().size(); }

const juce::String T8meProcessor::getProgramName (int index)
{
    const auto& p = P::factoryPresets();
    return juce::isPositiveAndBelow (index, (int) p.size()) ? juce::String (p[(size_t) index].name) : juce::String();
}

void T8meProcessor::setCurrentProgram (int index)
{
    const auto& presets = P::factoryPresets();
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return;
    currentProgram = index;

    // Everything to its default, then the preset. Bypass, Snap and the curves you drew are left alone.
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (rp->getParameterID() != P::bypass && rp->getParameterID() != P::snap)
                rp->setValueNotifyingHost (rp->getDefaultValue());
    for (const auto& [id, value] : presets[(size_t) index].values)
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (value));
}

//==============================================================================
t8me::Curve T8meProcessor::getCurve (int deck, int slot) const
{
    const juce::SpinLock::ScopedLockType lock (curveLock);
    return curves.decks[(size_t) juce::jlimit (0, 1, deck)][(size_t) juce::jlimit (0, t8me::slotCount (deck) - 1, slot)];
}

void T8meProcessor::setCurve (int deck, int slot, const t8me::Curve& c)
{
    if (! juce::isPositiveAndBelow (deck, 2) || ! juce::isPositiveAndBelow (slot, t8me::slotCount (deck)))
        return;
    {
        const juce::SpinLock::ScopedLockType lock (curveLock);
        curves.decks[(size_t) deck][(size_t) slot] = c;
        curvesChanged.store (true);
    }
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); // so FL knows the project changed
}

bool T8meProcessor::isCurveEdited (int deck, int slot) const
{
    return getCurve (deck, slot) != t8me::factoryCurve (deck, slot);
}

//==============================================================================
void T8meProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    state.setProperty ("uiPage", uiPage.load(), nullptr);
    // Only the curves you changed are saved: the rest come from the plugin
    juce::ValueTree drawn ("Curves");
    for (int d = 0; d < 2; ++d)
        for (int s = 0; s < t8me::slotCount (d); ++s)
            if (isCurveEdited (d, s))
            {
                const auto c = getCurve (d, s);
                juce::StringArray nums;
                for (int i = 0; i < c.n; ++i)
                    for (float v : { c.p[(size_t) i].x, c.p[(size_t) i].y, c.p[(size_t) i].bend })
                        nums.add (juce::String (v, 9));
                juce::ValueTree t ("Curve");
                t.setProperty ("deck", d, nullptr);
                t.setProperty ("slot", s, nullptr);
                t.setProperty ("points", nums.joinIntoString (" "), nullptr);
                drawn.appendChild (t, nullptr);
            }
    state.appendChild (drawn, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void T8meProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml (*xml);
    currentProgram = juce::jlimit (0, getNumPrograms() - 1, (int) tree.getProperty ("program", 0));
    uiPage.store (juce::jlimit (0, 2, (int) tree.getProperty ("uiPage", 0)));

    t8me::CurveBank loaded;
    if (auto drawn = tree.getChildWithName ("Curves"); drawn.isValid())
    {
        for (const auto& t : drawn)
        {
            const int d = t.getProperty ("deck", -1), s = t.getProperty ("slot", -1);
            juce::StringArray nums;
            nums.addTokens (t.getProperty ("points").toString(), " ", {});
            if (! juce::isPositiveAndBelow (d, 2) || ! juce::isPositiveAndBelow (s, t8me::slotCount (d)) || nums.size() < 6)
                continue;
            std::vector<t8me::CurvePoint> pts;
            for (int i = 0; i + 2 < nums.size(); i += 3)
                pts.push_back ({ nums[i].getFloatValue(), nums[i + 1].getFloatValue(), nums[i + 2].getFloatValue() });
            loaded.decks[(size_t) d][(size_t) s] = t8me::Curve::from (pts.data(), (int) pts.size());
        }
        tree.removeChild (drawn, nullptr);
    }
    {
        const juce::SpinLock::ScopedLockType lock (curveLock);
        curves = loaded;
        curvesChanged.store (true);
    }
    apvts.replaceState (tree);
}

//==============================================================================
juce::AudioProcessorEditor* T8meProcessor::createEditor() { return new T8meEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new T8meProcessor(); }
