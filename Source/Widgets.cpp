#include "Widgets.h"

namespace t8me::ui
{
//==============================================================================
LookAndFeel::LookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, colours::accent.withAlpha (0.4f));
    setColour (juce::Label::textColourId, colours::text);
    setColour (juce::ComboBox::backgroundColourId, colours::panel);
    setColour (juce::ComboBox::outlineColourId, colours::panelEdge);
    setColour (juce::ComboBox::textColourId, colours::text);
    setColour (juce::ComboBox::arrowColourId, colours::accent);
    setColour (juce::PopupMenu::backgroundColourId, colours::panel);
    setColour (juce::PopupMenu::textColourId, colours::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent.withAlpha (0.3f));
    setColour (juce::TextButton::buttonColourId, colours::panel);
    setColour (juce::TextButton::textColourOffId, colours::text);
    setColour (juce::ToggleButton::textColourId, colours::text);
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                    float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float track = juce::jmax (2.0f, radius * 0.09f); // thinner track = crisper look
    const float angle = startAngle + pos * (endAngle - startAngle);
    const bool enabled = slider.isEnabled();
    // Square (butt) ends and mitred joints instead of rounded caps -> sharper knob
    const juce::PathStrokeType sharpStroke (track, juce::PathStrokeType::mitered, juce::PathStrokeType::butt);

    // body with a thin crisp outline
    const float br = radius * 0.70f;
    g.setColour (colours::panel.brighter (0.15f));
    g.fillEllipse (c.x - br, c.y - br, br * 2.0f, br * 2.0f);
    g.setColour (colours::panelEdge.brighter (0.25f));
    g.drawEllipse (c.x - br, c.y - br, br * 2.0f, br * 2.0f, 1.0f);

    // background arc
    juce::Path bgArc;
    bgArc.addCentredArc (c.x, c.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::panelEdge);
    g.strokePath (bgArc, sharpStroke);

    // value arc: bipolar ranges (e.g. -12..+12 dB) draw from the centre
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float zeroPos = bipolar ? (float) slider.valueToProportionOfLength (0.0) : 0.0f;
    const float from = startAngle + zeroPos * (endAngle - startAngle);
    if (std::abs (angle - from) > 0.001f)
    {
        juce::Path valArc;
        valArc.addCentredArc (c.x, c.y, radius - track, radius - track, 0.0f,
                              juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (enabled ? colours::accent : colours::dimText);
        g.strokePath (valArc, sharpStroke);
    }

    // pointer: tapered needle with a sharp tip
    juce::Path needle;
    const float tip = br * 0.92f, base = br * 0.25f, hw = juce::jmax (1.5f, radius * 0.045f);
    needle.addTriangle (-hw, -base, hw, -base, 0.0f, -tip);
    g.setColour (enabled ? colours::text : colours::dimText);
    g.fillPath (needle, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
}

void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();

    if (b.getButtonText().isEmpty())
    {
        // power button: circle with a glowing dot
        const float d = juce::jmin (r.getWidth(), r.getHeight());
        auto circle = r.withSizeKeepingCentre (d, d);
        g.setColour (on ? colours::accent : colours::panelEdge.brighter (highlighted ? 0.3f : 0.0f));
        g.drawEllipse (circle.reduced (1.5f), 1.5f);
        g.fillEllipse (circle.reduced (d * 0.32f));
        return;
    }

    // text toggles, pill shaped. Bypass lights up red; tabs and solo use the accent.
    const bool accentStyle = b.getProperties().contains ("accentToggle");
    const auto onCol = accentStyle ? colours::accent : colours::gr;
    g.setColour (on ? onCol.withAlpha (0.9f) : colours::panel.brighter (highlighted ? 0.1f : 0.0f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (on ? onCol : colours::panelEdge);
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
    g.setColour (on ? (accentStyle ? colours::bg : juce::Colours::white) : colours::text);
    g.setFont (font (r.getHeight() < 20.0f ? 11.0f : 13.0f, true));
    g.drawText (b.getButtonText(), r, juce::Justification::centred);
}

juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (font (12.0f));
    l->setJustificationType (juce::Justification::centred);
    return l;
}

//==============================================================================
Knob::Knob (juce::AudioProcessorValueTreeState& apvts, const char* paramId, const juce::String& title)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    addAndMakeVisible (slider);

    label.setText (title, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (font (12.0f, true));
    label.setColour (juce::Label::textColourId, colours::dimText);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId, slider);

    if (auto* p = apvts.getParameter (paramId))
    {
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
        slider.setTooltip (p->getName (64) + "  (double-click to reset)");
    }
}

void Knob::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (16));
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::jmax (40, r.getWidth()), 18);
    slider.setBounds (r);
}

//==============================================================================
Section::Section (juce::AudioProcessorValueTreeState& apvts, const juce::String& t, const char* powerParamId, int cols)
    : title (t), columns (juce::jmax (1, cols))
{
    if (powerParamId != nullptr)
    {
        power.setTooltip ("Enable / disable " + title);
        power.onStateChange = [this] { repaint(); }; // title dims when the section is off
        addAndMakeVisible (power);
        powerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, powerParamId, power);
    }
}

void Section::addKnob (juce::AudioProcessorValueTreeState& apvts, const char* paramId, const juce::String& t)
{
    knobs.push_back (std::make_unique<Knob> (apvts, paramId, t));
    addAndMakeVisible (*knobs.back());
}

void Section::addHeaderToggle (juce::AudioProcessorValueTreeState& apvts, const char* paramId, const juce::String& text)
{
    headerToggle.setButtonText (text);
    headerToggle.getProperties().set ("accentToggle", true);
    headerToggle.setTooltip ("Listen to this band on its own");
    addAndMakeVisible (headerToggle);
    headerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId, headerToggle);
    resized();
}

juce::Rectangle<int> Section::getContentArea() const
{
    auto r = getLocalBounds().reduced (8).withTrimmedTop (26);
    if (activityStyle != ActivityStyle::none)
        r.removeFromTop (14);
    return r;
}

juce::Rectangle<int> Section::activityBounds() const
{
    return getLocalBounds().reduced (12, 0).withTrimmedTop (32).withHeight (8);
}

bool Section::isActive() const
{
    return powerAttachment == nullptr || power.getToggleState();
}

void Section::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (r, 8.0f, 1.0f);

    g.setColour (isActive() ? colours::text : colours::dimText);
    g.setFont (font (13.0f, true));
    g.drawText (title, getLocalBounds().reduced (12, 0).removeFromTop (30), juce::Justification::centredLeft);

    if (activityStyle == ActivityStyle::none)
        return;
    auto a = activityBounds().toFloat();
    g.setColour (colours::bg);
    g.fillRoundedRectangle (a, 3.0f);
    const float v = isActive() ? activityDb : 0.0f;
    if (activityStyle == ActivityStyle::bipolar)
    {
        // centre = no change; right (accent) = boost, left (blue) = cut
        const float mid = a.getCentreX();
        const float w = juce::jlimit (-1.0f, 1.0f, v / 12.0f) * a.getWidth() * 0.5f;
        g.setColour (v >= 0.0f ? colours::accent : colours::accent2);
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (mid, mid + w), a.getY() + 1.0f,
                                                                 juce::jmax (mid, mid + w), a.getBottom() - 1.0f));
        g.setColour (colours::dimText.withAlpha (0.6f));
        g.drawVerticalLine ((int) mid, a.getY(), a.getBottom());
    }
    else
    {
        const float w = juce::jlimit (0.0f, 1.0f, v / 12.0f) * a.getWidth();
        g.setColour (colours::gr);
        g.fillRect (a.withWidth (w).reduced (0.0f, 1.0f));
    }
}

void Section::resized()
{
    power.setBounds (getWidth() - 30, 7, 18, 18);
    headerToggle.setBounds (getWidth() - 58, 7, 48, 18);

    auto area = getContentArea().withTrimmedTop (topInset).withTrimmedLeft (leftInset).withTrimmedBottom (bottomInset);
    if (knobs.empty())
        return;
    const int rows = ((int) knobs.size() + columns - 1) / columns;
    const int cw = area.getWidth() / columns;
    const int rh = area.getHeight() / rows;
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const int col = (int) i % columns, row = (int) i / columns;
        knobs[i]->setBounds (area.getX() + col * cw, area.getY() + row * rh, cw, rh);
    }
}
} // namespace t8me::ui
