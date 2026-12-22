// T8ME - the V.O.I.D look: colours, knobs, sections and buttons, shared with Critical Line
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace t8me::ui
{
namespace colours
{
    const juce::Colour bg        { 0xff08080a }; // near-black
    const juce::Colour panel     { 0xff111114 };
    const juce::Colour panelEdge { 0xff26262c };
    const juce::Colour text      { 0xffe2e2e6 };
    const juce::Colour dimText   { 0xff85858f };
    const juce::Colour accent    { 0xffe88a8c }; // pale red
    const juce::Colour accent2   { 0xff4fb3d9 }; // cool blue for level meters
    const juce::Colour gr        { 0xffd8352f }; // deeper red for gain reduction / overs (distinct from the accent)
    const juce::Colour ok        { 0xff6cc070 };
}

inline juce::Font font (float h, bool bold = false)
{
    auto opts = juce::FontOptions (h);
    return juce::Font (bold ? opts.withStyle ("Bold") : opts);
}

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

//==============================================================================
class Knob final : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState&, const char* paramId, const juce::String& title);
    void resized() override;

private:
    juce::Slider slider;
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

//==============================================================================
// Rounded panel with a title and an optional power button.
class Section final : public juce::Component
{
public:
    Section (juce::AudioProcessorValueTreeState&, const juce::String& title, const char* powerParamId, int columns);
    void addKnob (juce::AudioProcessorValueTreeState&, const char* paramId, const juce::String& title);
    void setContentTopInset (int px) { topInset = px; resized(); }
    void setContentLeftInset (int px) { leftInset = px; resized(); }
    void setContentBottomInset (int px) { bottomInset = px; resized(); }
    // A text toggle in the header (e.g. SOLO), placed where the power button would be.
    void addHeaderToggle (juce::AudioProcessorValueTreeState&, const char* paramId, const juce::String& text);

    // Small live meter under the title. Bipolar: transient gain change (-12..+12 dB).
    // Otherwise: reduction amount (0..12 dB).
    enum class ActivityStyle { none, bipolar, reduction };
    void setActivityStyle (ActivityStyle s) { activityStyle = s; resized(); }
    void setActivity (float db) { if (! juce::exactlyEqual (db, activityDb)) { activityDb = db; repaint (activityBounds()); } }
    juce::Rectangle<int> getContentArea() const;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Rectangle<int> activityBounds() const;
    bool isActive() const;

    juce::String title;
    int columns = 2, topInset = 0, leftInset = 0, bottomInset = 0;
    juce::ToggleButton power, headerToggle;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment, headerAttachment;
    ActivityStyle activityStyle = ActivityStyle::none;
    float activityDb = 0.0f;
    std::vector<std::unique_ptr<Knob>> knobs;
};
} // namespace t8me::ui
