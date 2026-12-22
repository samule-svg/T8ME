// Whole-plugin tests for T8ME (JUCE). They run the real AudioProcessor the way a DAW does, then load
// the built T8ME.vst3 through JUCE's VST3 host and check it again.
//
//   cmake -B build -DT8ME_BUILD_HOST_TESTS=ON && cmake --build build
//   build/T8MEHostTests_artefacts/Release/T8MEHostTests "build/T8ME_artefacts/Release/VST3/T8ME.vst3" [screenshot-prefix]

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <set>

namespace P = t8me::params;

namespace
{
int passes = 0, failures = 0;
void check (bool ok, const juce::String& what)
{
    if (ok) ++passes;
    else { ++failures; std::cout << "  FAIL: " << what << std::endl; }
}
void section (const juce::String& name) { std::cout << "\n== " << name << std::endl; }

struct SongPosition final : juce::AudioPlayHead
{
    double bpm = 120.0, sr = 48000.0;
    juce::int64 samples = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (bpm);
        i.setIsPlaying (true);
        i.setTimeInSamples (samples);
        i.setPpqPosition ((double) samples / sr * bpm / 60.0);
        return i;
    }
};

void setParam (juce::AudioProcessorValueTreeState& s, const juce::String& id, float value)
{
    if (auto* p = s.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (value));
    else check (false, "no parameter " + id);
}

std::unique_ptr<T8meProcessor> make (double sr, int block)
{
    auto p = std::make_unique<T8meProcessor>();
    p->setPlayConfigDetails (2, 2, sr, block);
    p->prepareToPlay (sr, block);
    return p;
}

struct Stats { float peak = 0.0f; bool finite = true; };
using Signal = std::function<float (juce::int64)>;

Stats run (juce::AudioProcessor& p, SongPosition& song, int block, double seconds, const Signal& signal, std::vector<float>* out = nullptr)
{
    Stats st;
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    p.setPlayHead (&song);
    const int total = (int) (seconds * song.sr);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 2, n);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
                view.setSample (c, i, signal (song.samples + i));
        p.processBlock (view, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float v = view.getSample (c, i);
                st.finite = st.finite && std::isfinite (v);
                st.peak = std::max (st.peak, std::abs (v));
            }
        if (out != nullptr) out->insert (out->end(), view.getReadPointer (0), view.getReadPointer (0) + n);
        song.samples += n;
    }
    p.setPlayHead (nullptr);
    return st;
}

Signal sine (double f, double sr, float a = 0.5f)
{
    return [=] (juce::int64 n) { return a * (float) std::sin (juce::MathConstants<double>::twoPi * f * (double) n / sr); };
}

// ------------------------------------------------------------------------------------------
void testParameters()
{
    section ("Parameters: every one has a name, and its text reads back when typed in");
    T8meProcessor p;
    std::set<juce::String> names;
    for (auto* param : p.getParameters())
    {
        auto* r = dynamic_cast<juce::RangedAudioParameter*> (param);
        check (r != nullptr, "ranged");
        if (r == nullptr) continue;
        const auto id = r->getParameterID();
        check (names.insert (r->getName (64)).second, "unique name: " + r->getName (64));
        for (float v : { 0.0f, 0.13f, 0.5f, 0.77f, 1.0f })
        {
            const auto text = r->getText (v, 64);
            check (text.isNotEmpty(), "has display text: " + id);
            const auto back = r->getText (r->getValueForText (text), 64);
            check (back == text, "text round trip: " + id + " '" + text + "' -> '" + back + "'");
        }
    }
    std::cout << "  " << names.size() << " parameters" << std::endl;
    check (p.getBypassParameter() != nullptr, "the host's bypass is routed to the plugin's own");
}

void testRatesAndBlocks()
{
    section ("Every sample rate and block size");
    juce::Random rng (1);
    for (double sr : { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        for (int block : { 1, 7, 64, 441, 512, 4096, 8192 })
        {
            auto p = make (sr, block);
            p->setCurrentProgram (30);
            SongPosition song; song.sr = sr;
            const auto st = run (*p, song, block, block == 1 ? 0.3 : 1.0, [&rng] (juce::int64) { return rng.nextFloat() - 0.5f; });
            const auto tag = juce::String (sr) + " Hz, block " + juce::String (block);
            check (st.finite && st.peak < 1.2f, "finite and in range, " + tag);
            check (p->getLatencySamples() == t8me::TimeVolumeEngine::getLatency(), "latency reported, " + tag);
        }
}

void testLatencyAndBypass()
{
    section ("Latency: the start preset and the host bypass are the input, delayed by exactly what is reported");
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (bool bypassed : { false, true })
        {
            auto p = make (sr, 512);
            if (bypassed)
            {
                p->setCurrentProgram (39);
                setParam (p->apvts, P::bypass, 1.0f);
                setParam (p->apvts, P::inGain, 12.0f);
            }
            SongPosition song; song.sr = sr;
            std::vector<float> out;
            const auto in = sine (440.0, sr);
            run (*p, song, 512, 1.0, in, &out);
            int wrong = 0;
            for (size_t i = (size_t) (sr * 0.5); i < out.size(); ++i)
                wrong += juce::exactlyEqual (out[i], in ((juce::int64) i - p->getLatencySamples())) ? 0 : 1;
            check (wrong == 0, juce::String (sr) + (bypassed ? " Hz bypassed: " : " Hz: ") + juce::String (wrong) + " samples differ");
        }
}

void testAutomation()
{
    section ("Random automation of every parameter, and curves edited while it plays");
    auto p = make (48000.0, 256);
    SongPosition song;
    juce::Random rng (3);
    bool finite = true;
    float peak = 0.0f;
    for (int round = 0; round < 400; ++round)
    {
        for (auto* param : p->getParameters())
            if (rng.nextFloat() < 0.2f)
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (param); r->getParameterID() != P::inGain && r->getParameterID() != P::outGain)
                    r->setValueNotifyingHost (rng.nextFloat());
        auto c = p->getCurve (rng.nextInt (2), rng.nextInt (16));
        c.addPoint (rng.nextFloat(), rng.nextFloat());
        p->setCurve (rng.nextInt (2), rng.nextInt (16), c);
        song.bpm = 60.0 + rng.nextInt (140);
        const auto st = run (*p, song, 1 + rng.nextInt (1024), 0.05, [&rng] (juce::int64) { return rng.nextFloat() - 0.5f; });
        finite = finite && st.finite;
        peak = std::max (peak, st.peak);
    }
    check (finite && peak < 1.2f, "finite and in range (peak " + juce::String (peak, 2) + " from noise at 0.5)");
}

void testPresets()
{
    section ("Factory presets: valid values, unique names, all sound different, never touch your curves");
    auto p = make (44100.0, 512);
    check (p->getNumPrograms() == 40, juce::String (p->getNumPrograms()) + " presets");
    std::set<juce::String> names;
    for (const auto& preset : P::factoryPresets())
    {
        check (names.insert (preset.name).second, juce::String ("unique name: ") + preset.name);
        check (juce::String (preset.name).length() <= 24, juce::String ("fits FL's preset menu: ") + preset.name);
        for (const auto& [id, value] : preset.values)
        {
            auto* r = p->apvts.getParameter (id);
            check (r != nullptr, juce::String (preset.name) + ": no parameter " + id);
            if (r == nullptr) continue;
            const auto range = r->getNormalisableRange();
            check (value >= range.start && value <= range.end, juce::String (preset.name) + ": " + id + " out of range");
            check (juce::String (id) != P::bypass && juce::String (id) != P::snap, juce::String (preset.name) + " leaves bypass and Snap alone");
        }
    }
    t8me::Curve mine;
    mine.addPoint (0.3f, 0.7f);
    auto q = make (44100.0, 512);
    q->setCurve (0, 15, mine);
    setParam (q->apvts, P::snap, 2.0f);
    std::vector<std::vector<float>> renders;
    for (int i = 0; i < p->getNumPrograms(); ++i)
    {
        q->setCurrentProgram (i);
        check (q->getCurve (0, 15) == mine && juce::exactlyEqual (q->apvts.getRawParameterValue (P::snap)->load(), 2.0f),
               p->getProgramName (i) + " keeps drawn curves and Snap");
        auto r = make (44100.0, 512);
        r->setCurrentProgram (i);
        SongPosition song; song.sr = 44100.0;
        std::vector<float> out;
        // a tone that changes all the time, so any difference in time shows
        const auto st = run (*r, song, 512, 8.0, [] (juce::int64 n) { const double t = (double) n / 44100.0; return 0.5f * (float) std::sin (700.0 * t + 60.0 * t * t); }, &out);
        check (st.finite && st.peak <= 0.56f, p->getProgramName (i) + ": finite, no louder than the input (" + juce::String (st.peak, 3) + ")");
        double energy = 0;
        for (float v : out) energy += (double) v * v;
        check (std::sqrt (energy / (double) out.size()) > 0.05, p->getProgramName (i) + " makes sound");
        for (size_t o = 0; o < renders.size(); ++o)
        {
            double diff = 0;
            for (size_t k = 0; k < out.size(); k += 3) diff += std::abs ((double) out[k] - (double) renders[o][k]);
            check (diff / ((double) out.size() / 3.0) > 0.005, p->getProgramName (i) + " differs from " + p->getProgramName ((int) o));
        }
        renders.push_back (std::move (out));
    }
}

void testState()
{
    section ("Save and recall: parameters, drawn curves, preset and page");
    juce::Random rng (5);
    T8meProcessor a;
    a.setCurrentProgram (3);
    for (auto* param : a.getParameters()) param->setValueNotifyingHost (rng.nextFloat());
    for (int i = 0; i < 6; ++i)
    {
        auto c = a.getCurve (i % 2, i * 2);
        for (int k = 0; k < 9; ++k) c.addPoint (rng.nextFloat(), rng.nextFloat());
        c.p[2].bend = rng.nextFloat() * 2.0f - 1.0f;
        a.setCurve (i % 2, i * 2, c);
    }
    a.uiPage.store (2);
    juce::MemoryBlock block;
    a.getStateInformation (block);
    T8meProcessor b;
    b.setCurve (1, 9, t8me::Curve::flat (0.5f)); // must go back to the factory curve: the project didn't change it
    b.setStateInformation (block.getData(), (int) block.getSize());
    int diffs = 0, curveDiffs = 0;
    for (int i = 0; i < a.getParameters().size(); ++i)
    {
        auto *x = a.getParameters()[i], *y = b.getParameters()[i];
        diffs += x->isDiscrete() || x->isBoolean() ? (x->getCurrentValueAsText() != y->getCurrentValueAsText())
                                                   : std::abs (x->getValue() - y->getValue()) > 1.0e-6f;
    }
    for (int d = 0; d < 2; ++d)
        for (int s = 0; s < t8me::kSlots; ++s)
        {
            const auto x = a.getCurve (d, s), y = b.getCurve (d, s);
            bool same = x.n == y.n;
            for (size_t i = 0; same && i < (size_t) x.n; ++i)
                same = std::abs (x.p[i].x - y.p[i].x) < 1e-6f && std::abs (x.p[i].y - y.p[i].y) < 1e-6f && std::abs (x.p[i].bend - y.p[i].bend) < 1e-6f;
            curveDiffs += same ? 0 : 1;
        }
    check (diffs == 0, juce::String (diffs) + " parameters differ");
    check (curveDiffs == 0, juce::String (curveDiffs) + " curves differ");
    check (b.getCurrentProgram() == 3 && b.uiPage.load() == 2, "the preset and the page come back");
    b.setStateInformation ("garbage", 7);
    check (b.getCurrentProgram() == 3, "a corrupt state chunk is ignored");
}

// ------------------------------------------------------------------------------------------
template <typename T> T* findChild (juce::Component& c, int index = 0)
{
    std::function<T* (juce::Component&)> visit = [&] (juce::Component& x) -> T*
    {
        for (auto* k : x.getChildren())
        {
            if (! k->isVisible()) continue;
            if (auto* t = dynamic_cast<T*> (k); t != nullptr && index-- == 0) return t;
            if (auto* t = visit (*k)) return t;
        }
        return nullptr;
    };
    return visit (c);
}

juce::MouseEvent mouse (juce::Component& c, juce::Point<float> at, juce::Point<float> down, int mods)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (mods), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, down, now, 1, at != down };
}

void testEditing()
{
    section ("Drawing with the mouse: add, move, bend, delete, draw steps, undo; pads hold and latch");
    auto p = make (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    auto* c = findChild<t8me::ui::CurveEditor> (*ed);
    check (c != nullptr, "the curve editor is there");
    if (c == nullptr) return;
    const auto area = c->getLocalBounds().toFloat().withTrimmedLeft (44.0f).withTrimmedBottom (18.0f).reduced (8.0f, 8.0f); // same as CurveEditor::plot
    auto at = [&] (float x, float y) { return juce::Point<float> (area.getX() + x * area.getWidth(), area.getBottom() - y * area.getHeight()); };
    const int left = juce::ModifierKeys::leftButtonModifier, right = juce::ModifierKeys::rightButtonModifier;
    auto drag = [&] (juce::Point<float> a, juce::Point<float> b)
    {
        c->mouseDown (mouse (*c, a, a, left)); c->mouseDrag (mouse (*c, b, a, left)); c->mouseUp (mouse (*c, b, a, left));
    };
    c->mouseDoubleClick (mouse (*c, at (0.51f, 0.49f), at (0.51f, 0.49f), left));
    auto k = p->getCurve (0, 0);
    check (k.n == 3 && juce::approximatelyEqual (k.p[1].x, 0.5f) && juce::approximatelyEqual (k.p[1].y, 0.5f), "double-click adds a point, on the grid");
    drag (at (0.5f, 0.5f), at (0.75f, 0.25f));
    k = p->getCurve (0, 0);
    check (juce::approximatelyEqual (k.p[1].x, 0.75f) && juce::approximatelyEqual (k.p[1].y, 0.25f), "dragging moves it");
    drag (at (0.375f, 0.125f), at (0.375f, 0.05f));
    check (p->getCurve (0, 0).p[0].bend > 0.05f, "dragging the middle of a line bends it");
    c->undo();
    check (juce::exactlyEqual (p->getCurve (0, 0).p[0].bend, 0.0f), "undo straightens it again");
    c->mouseDown (mouse (*c, at (0.75f, 0.25f), at (0.75f, 0.25f), right));
    check (p->getCurve (0, 0).n == 2, "right-click deletes a point");
    c->undo(); c->undo(); c->undo();
    check (! p->isCurveEdited (0, 0) && ! c->canUndo(), "undo goes all the way back");
    c->setDrawMode (true);
    drag (at (0.03f, 0.5f), at (0.09f, 0.75f));
    k = p->getCurve (0, 0);
    check (std::abs (k.eval (0.03) - 0.5) < 1e-6 && std::abs (k.eval (0.09) - 0.75) < 1e-6 && std::abs (k.eval (0.5)) < 1e-6, "draw mode paints steps");
    c->restoreFactory();
    check (! p->isCurveEdited (0, 0), "restore brings the factory curve back");

    p->uiPage.store (2);
    ed.reset (p->createEditor());
    auto* pad = findChild<t8me::ui::PadButton> (*ed);
    check (pad != nullptr, "the pads are there");
    if (pad == nullptr) return;
    auto isOn = [&] { return p->apvts.getRawParameterValue (P::padStop)->load() >= 0.5f; };
    pad->mouseDown (mouse (*pad, {}, {}, left));   check (isOn(), "a pad is on while held");
    pad->mouseUp (mouse (*pad, {}, {}, left));     check (! isOn(), "and off when let go");
    pad->mouseDown (mouse (*pad, {}, {}, right));  pad->mouseUp (mouse (*pad, {}, {}, right));  check (isOn(), "right-click keeps it on");
    pad->mouseDown (mouse (*pad, {}, {}, left));   pad->mouseUp (mouse (*pad, {}, {}, left));   check (! isOn(), "the next click lets it go");
}

void testEditor (const juce::String& prefix)
{
    section ("The editor: every page opens and resizes (and renders a screenshot)");
    const char* pages[] = { "time", "volume", "perform" };
    for (int page = 0; page < 3; ++page)
    {
        auto p = make (48000.0, 512);
        p->uiPage.store (page);
        setParam (p->apvts, P::timeSlot, page == 0 ? 10.0f : 12.0f);
        setParam (p->apvts, P::volSlot, page == 0 ? 0.0f : 1.0f);
        if (page == 1) setParam (p->apvts, P::timeSlot, 0.0f);
        if (page == 2) setParam (p->apvts, P::padHalf, 1.0f);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        check (ed != nullptr && p->uiPage.load() == page, juce::String ("opens on the ") + pages[page] + " page");
        if (ed == nullptr) continue;
        SongPosition song;
        juce::Random rng (6);
        for (int i = 0; i < 94; ++i)
        {
            run (*p, song, 512, 0.04, [&rng] (juce::int64 n)
                 { const double t = (double) (n % 24000) / 48000.0;
                   return (float) (0.6 * std::exp (-t * 9.0) * std::sin (330.0 * t) + 0.25 * (rng.nextFloat() - 0.5f) * std::exp (-(double) (n % 12000) / 2500.0)); });
            juce::MessageManager::getInstance()->runDispatchLoopUntil (12);
        }
        for (float scale : { 0.75f, 1.5f, 1.0f })
        {
            ed->setSize (juce::roundToInt (T8meEditor::kBaseW * scale), juce::roundToInt (T8meEditor::kBaseH * scale));
            check (ed->createComponentSnapshot (ed->getLocalBounds()).isValid(), "draws at " + juce::String (scale));
        }
        // every slot shows a picture of its curve: something is drawn above each caption
        if (auto* grid = findChild<t8me::ui::SlotGrid> (*ed))
        {
            const auto shot = grid->createComponentSnapshot (grid->getLocalBounds());
            const int cols = page == 2 ? 4 : 8, rows = 16 / cols;
            const int w = (grid->getWidth() - 5 * (cols - 1)) / cols, h = (grid->getHeight() - 5 * (rows - 1)) / rows;
            for (int i = 0; i < 16; ++i)
            {
                int bright = 0;
                for (int x = 5; x < w - 5; ++x)
                    for (int y = 3; y < h - 19; ++y)
                        bright += shot.getPixelAt ((i % cols) * (w + 5) + x, (i / cols) * (h + 5) + y).getBrightness() > 0.35f ? 1 : 0;
                check (bright > w / 2, juce::String (pages[page]) + " page: slot " + juce::String (i + 1) + " shows its curve (" + juce::String (bright) + " px)");
            }
        }
        else check (false, "the slots are there");
        if (prefix.isNotEmpty())
        {
            const auto shot = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
            const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (prefix + "_" + pages[page] + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            check (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (shot, stream), "screenshot " + file.getFileName());
        }
    }
}

void testHosted (const juce::String& path)
{
    section ("The built VST3, loaded the way FL Studio loads it");
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, path);
    check (found.size() == 1, "one plugin in " + path);
    if (found.isEmpty()) return;
    check (found[0]->name == "T8ME" && ! found[0]->isInstrument, "an effect named T8ME");
    for (double sr : { 44100.0, 96000.0 })
    {
        juce::String error;
        auto inst = format.createInstanceFromDescription (*found[0], sr, 512, error);
        check (inst != nullptr, "instantiates at " + juce::String (sr) + " Hz " + error);
        if (inst == nullptr) continue;
        inst->setPlayConfigDetails (2, 2, sr, 512);
        inst->prepareToPlay (sr, 512);
        T8meProcessor reference;
        check (inst->getParameters().size() >= reference.getParameters().size(), "exposes every parameter");
        check (inst->getNumPrograms() == reference.getNumPrograms(), "exposes the presets");
        check (inst->getLatencySamples() == t8me::TimeVolumeEngine::getLatency(), "reports its latency");

        // The song position gets through: the 1/8 gate closes on the off-beat sixteenths of the host's beat
        for (auto* param : inst->getParameters())
        {
            if (param->getName (64) == "Volume Curve") param->setValue (param->getValueForText ("4 Gate 1/8"));
        }
        SongPosition song; song.sr = sr; song.samples = (juce::int64) (sr * 4.0);
        std::vector<float> out;
        const auto st = run (*inst, song, 512, 2.0, [] (juce::int64) { return 0.5f; }, &out);
        check (st.finite, "finite");
        check (std::abs (out[(size_t) (sr * 1.05)] - 0.5f) < 0.001f && std::abs (out[(size_t) (sr * 1.2)]) < 0.001f, "the gate follows the host's song position");
        std::unique_ptr<juce::AudioProcessorEditor> ed (inst->createEditorAndMakeActive());
        check (ed != nullptr, "the editor opens");
        ed.reset();
        inst->releaseResources();
    }
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    testParameters();
    testRatesAndBlocks();
    testLatencyAndBypass();
    testAutomation();
    testPresets();
    testState();
    testEditing();
    testEditor (argc > 2 ? juce::String (argv[2]) : juce::String());
    if (argc > 1) testHosted (juce::String (argv[1]));
    std::cout << "\n" << passes + failures << " checks, " << failures << " failed" << std::endl;
    return failures == 0 ? 0 : 1;
}
