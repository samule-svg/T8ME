#pragma once

#include "PluginProcessor.h"
#include "Widgets.h"

namespace t8me::ui
{
//==============================================================================
// The big drawable curve. TIME: height = how far back the sound is read, colour = the speed that
// gives. VOLUME: height = level. The output of the last cycle is drawn behind the curve.
class CurveEditor final : public juce::Component, public juce::SettableTooltipClient
{
public:
    CurveEditor (T8meProcessor&, int deck);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void update(); // timer, only while visible

    void undo();
    bool canUndo() const { return ! history.empty(); }
    void clearCurve();
    void restoreFactory();
    void setGrid (int divisions) { grid = divisions; repaint(); } // 0 = off
    int getGrid() const { return grid; }
    void setDrawMode (bool); // drag = draw: steps in the 16 slots, freehand in the custom curve
    bool isCustom() const { return slot == kCustomSlot; }

private:
    struct Edit { int slot; Curve before; };
    enum class Drag { none, point, bend, paint, freehand };

    int slotNow() const;
    double beatsNow() const;
    juce::Rectangle<float> plot() const;
    juce::Point<float> toScreen (double x, double y) const;
    juce::Point<float> toCurve (juce::Point<float>) const;
    float snapX (float x) const;
    float snapY (float y) const;
    int pointAt (juce::Point<float>) const;
    int bendHandleAt (juce::Point<float>) const;
    juce::Point<float> bendHandle (int segment) const;
    void begin();
    void commit();
    void paintCell (juce::Point<float>);
    void drawFreehand (juce::Point<float>, bool keepLevel);

    T8meProcessor& proc;
    const int deck;
    Curve curve;               // what is shown, and what is being dragged
    int slot = -1, grid = 16;
    double beats = 4.0;
    float amount = 1.0f, playhead = 0.0f;
    bool active = true, drawMode = false;
    std::array<float, (size_t) EngineMeters::kBins> scope {};
    Drag drag = Drag::none;
    int dragIndex = -1, hoverPoint = -1, hoverBend = -1;
    float dragStartY = 0.0f, dragStartBend = 0.0f;
    Curve beforeDrag;
    std::vector<Edit> history;
    std::array<float, (size_t) Curve::kColumns> stroke {};
    int strokeFirst = 0, strokeLast = -1, strokeAt = 0;
};

//==============================================================================
// The 16 curves of a deck, as small pictures. Click one to play it (it waits for Snap).
class SlotGrid final : public juce::Component, public juce::SettableTooltipClient
{
public:
    SlotGrid (T8meProcessor&, int deck, int columns);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void update();

private:
    juce::Rectangle<int> cell (int i) const;
    T8meProcessor& proc;
    const int deck, columns;
    std::array<Curve, (size_t) kSlots> shown;
    int wanted = -1, playing = -1;
    bool blink = false;
    int blinkCount = 0;
};

//==============================================================================
// Hold to play, right-click (or shift-click) to latch
class PadButton final : public juce::Component, public juce::SettableTooltipClient
{
public:
    PadButton (T8meProcessor&, const char* paramId, const juce::String& title, const juce::String& subtitle);
    ~PadButton() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void update();

private:
    void set (bool);
    juce::RangedAudioParameter& param;
    juce::String title, subtitle;
    bool on = false, held = false, latched = false;
};

//==============================================================================
class MeterPanel final : public juce::Component
{
public:
    explicit MeterPanel (T8meProcessor&);
    void paint (juce::Graphics&) override;
    void update();

private:
    struct Ballistic
    {
        float value = -150.0f, hold = -150.0f;
        int holdFrames = 0;
        void push (float v, float fallPerFrame);
    };
    void drawVBar (juce::Graphics&, juce::Rectangle<float>, float db, float holdDb, const juce::String& caption);
    T8meProcessor& proc;
    Ballistic inPk, outPk;
    float speed = 1.0f, delay = 0.0f, gain = 1.0f, bpm = 120.0f;
    double beat = 0.0;
};
} // namespace t8me::ui

//==============================================================================
class T8meEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit T8meEditor (T8meProcessor&);
    ~T8meEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kBaseW = 1180, kBaseH = 680; // the design size; the window scales it
    static constexpr int kHeaderH = 78;

private:
    void timerCallback() override;
    void showPage (int page);

    // A deck's page: the curve with its tools, the 16 slots, and the knobs
    struct DeckPage final : public juce::Component
    {
        DeckPage (T8meProcessor&, int deck);
        void resized() override;
        void update();
        const int deck;
        t8me::ui::Section curveSec, slotSec, knobSec;
        t8me::ui::CurveEditor editor;
        t8me::ui::SlotGrid slots;
        T8meProcessor& proc;
        juce::ToggleButton customButton { "CUSTOM CURVE" }, drawButton { "DRAW" };
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> customAttachment;
        bool custom = false;
        juce::TextButton undoButton { "Undo" }, clearButton { "Clear" }, restoreButton { "Restore" };
        juce::ComboBox gridBox;
    };

    struct PerformPage final : public juce::Component
    {
        explicit PerformPage (T8meProcessor&);
        void resized() override;
        void update();
        t8me::ui::Section padSec, setSec, timeSec, volSec;
        std::vector<std::unique_ptr<t8me::ui::PadButton>> pads;
        t8me::ui::SlotGrid timeSlots, volSlots;
        T8meProcessor& proc;
        juce::ToggleButton customButton { "CUSTOM CURVE" };
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> customAttachment;
    };

    T8meProcessor& proc;
    t8me::ui::LookAndFeel lnf;
    juce::Component content; // laid out at kBaseW x kBaseH, scaled as a whole when resizing
    juce::Image logo1x, logo2x;

    DeckPage timePage, volumePage;
    PerformPage performPage;
    juce::ToggleButton tabs[3];
    t8me::ui::MeterPanel meters;
    t8me::ui::Section levels;
    juce::ComboBox presetBox;
    juce::ToggleButton bypassButton { "Bypass" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    juce::TooltipWindow tooltips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (T8meEditor)
};
