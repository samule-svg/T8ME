#include "PluginEditor.h"
#include "BinaryData.h"

namespace P = t8me::params;

namespace t8me::ui
{
namespace
{
int paramIndex (T8meProcessor& p, const char* id) { return juce::roundToInt (p.apvts.getRawParameterValue (id)->load()); }

bool customOn (T8meProcessor& p) { return p.apvts.getRawParameterValue (P::timeCustom)->load() >= 0.5f; }

void setParamGesture (juce::RangedAudioParameter& p, float value)
{
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.convertTo0to1 (value));
    p.endChangeGesture();
}

// Goes to a slot, or to the hand-drawn time curve
void selectSlot (T8meProcessor& p, int deck, int slot)
{
    if (deck == deckTime && customOn (p) != (slot == kCustomSlot))
        setParamGesture (*p.apvts.getParameter (P::timeCustom), slot == kCustomSlot ? 1.0f : 0.0f);
    if (slot < kSlots)
        setParamGesture (*p.apvts.getParameter (deck == deckTime ? P::timeSlot : P::volSlot), (float) slot);
}

void setUpCustomButton (T8meProcessor& p, juce::ToggleButton& b, std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>& a)
{
    b.getProperties().set ("accentToggle", true);
    b.setTooltip ("Play the time curve you draw by hand instead of the 16 curves. Turn it on, then draw in the TIME page");
    a = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, P::timeCustom, b);
}

// Blinks while Snap keeps the change waiting, like the slots do
void blinkCustomButton (T8meProcessor& p, juce::ToggleButton& b)
{
    const bool playing = p.getMeters().activeSlot[deckTime].load() == kCustomSlot;
    b.setAlpha (customOn (p) != playing && (juce::Time::getMillisecondCounter() / 170) % 2 != 0 ? 0.45f : 1.0f);
}

// Normal and faster = accent, slower = paler, standing still = grey, backwards = blue
juce::Colour speedColour (double speed)
{
    if (speed < -0.02) return colours::accent2;
    if (speed < 0.06)  return colours::dimText;
    return speed < 0.97 ? colours::accent.interpolatedWith (colours::text, 0.45f) : colours::accent;
}

juce::String speedText (double speed)
{
    if (std::abs (speed) < 0.02) return "stopped";
    return juce::String (std::abs (speed), 2) + "x" + (speed < 0.0 ? " reverse" : "");
}

void strokeCurve (juce::Graphics& g, const Curve& c, juce::Rectangle<float> r, float width)
{
    juce::Path p;
    bool started = false; // Path::isEmpty() stays true until there is a line, so it can't tell
    for (int i = 0; i < c.n - 1; ++i)
    {
        const auto& a = c.p[(size_t) i];
        const auto& b = c.p[(size_t) i + 1];
        const int steps = sameValue (a.bend, 0.0f) ? 1 : 12;
        const double e = bendExponent (a.bend);
        for (int k = i == 0 ? 0 : 1; k <= steps; ++k)
        {
            const double x = (double) a.x + ((double) b.x - (double) a.x) * k / steps;
            const juce::Point<float> pt (r.getX() + (float) x * r.getWidth(),
                                         r.getBottom() - (float) (k == steps ? (double) b.y : c.valueIn (i, x, e)) * r.getHeight());
            if (started) p.lineTo (pt); else p.startNewSubPath (pt);
            started = true;
        }
    }
    g.strokePath (p, juce::PathStrokeType (width));
}
} // namespace

//==============================================================================
CurveEditor::CurveEditor (T8meProcessor& p, int d) : proc (p), deck (d)
{
    update();
}

int CurveEditor::slotNow() const
{
    if (deck == deckTime && customOn (proc))
        return kCustomSlot;
    return juce::jlimit (0, kSlots - 1, paramIndex (proc, deck == deckTime ? P::timeSlot : P::volSlot));
}
double CurveEditor::beatsNow() const { return P::cycleBeats()[(size_t) juce::jlimit (0, 4, paramIndex (proc, deck == deckTime ? P::timeLen : P::volLen))]; }

juce::Rectangle<float> CurveEditor::plot() const
{
    return getLocalBounds().toFloat().withTrimmedLeft (44.0f).withTrimmedBottom (18.0f).reduced (8.0f, 8.0f);
}

juce::Point<float> CurveEditor::toScreen (double x, double y) const
{
    const auto r = plot();
    return { r.getX() + (float) x * r.getWidth(), r.getBottom() - (float) y * r.getHeight() };
}

juce::Point<float> CurveEditor::toCurve (juce::Point<float> s) const
{
    const auto r = plot();
    return { juce::jlimit (0.0f, 1.0f, (s.x - r.getX()) / r.getWidth()), juce::jlimit (0.0f, 1.0f, (r.getBottom() - s.y) / r.getHeight()) };
}

float CurveEditor::snapX (float x) const { return grid > 0 ? std::round (x * (float) grid) / (float) grid : x; }
float CurveEditor::snapY (float y) const
{
    // On the time curve the same grid applies upwards, so repeats and exact speeds are easy to draw
    const int g = deck == deckTime ? grid : (grid > 0 ? 20 : 0);
    return g > 0 ? std::round (y * (float) g) / (float) g : y;
}

int CurveEditor::pointAt (juce::Point<float> s) const
{
    int best = -1;
    float bestDist = 9.0f;
    for (int i = 0; i < curve.n; ++i)
    {
        const float d = toScreen (curve.p[(size_t) i].x, curve.p[(size_t) i].y).getDistanceFrom (s);
        if (d < bestDist) { best = i; bestDist = d; }
    }
    return best;
}

juce::Point<float> CurveEditor::bendHandle (int i) const
{
    const auto& a = curve.p[(size_t) i];
    const auto& b = curve.p[(size_t) i + 1];
    if (b.x - a.x < 0.02f || std::abs (b.y - a.y) < 0.02f)
        return { -1000.0f, -1000.0f }; // nothing to bend
    const double x = ((double) a.x + (double) b.x) * 0.5;
    return toScreen (x, curve.valueIn (i, x, bendExponent (a.bend)));
}

int CurveEditor::bendHandleAt (juce::Point<float> s) const
{
    for (int i = 0; i < curve.n - 1; ++i)
        if (bendHandle (i).getDistanceFrom (s) < 8.0f)
            return i;
    return -1;
}

void CurveEditor::begin() { beforeDrag = curve; }

void CurveEditor::commit()
{
    if (curve == beforeDrag)
        return;
    history.push_back ({ slot, beforeDrag });
    if (history.size() > 100)
        history.erase (history.begin());
    proc.setCurve (deck, slot, curve);
    repaint();
}

void CurveEditor::undo()
{
    if (history.empty())
        return;
    const auto e = history.back();
    history.pop_back();
    proc.setCurve (deck, e.slot, e.before);
    if (e.slot != slotNow())   // the change was in another slot: go there, so it can be seen
        selectSlot (proc, deck, e.slot);
    update();
}

void CurveEditor::setDrawMode (bool b)
{
    if (drag != Drag::none)
        commit();
    drag = Drag::none;
    drawMode = b;
    hoverPoint = hoverBend = -1;
    setMouseCursor (b ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void CurveEditor::clearCurve()
{
    begin();
    curve = Curve::flat (deck == deckTime ? 0.0f : 1.0f);
    commit();
}

void CurveEditor::restoreFactory()
{
    begin();
    curve = factoryCurve (deck, slot);
    commit();
}

void CurveEditor::paintCell (juce::Point<float> s)
{
    const auto c = toCurve (s);
    const int cells = grid > 0 ? grid : 64;
    const int k = juce::jlimit (0, cells - 1, (int) (c.x * (float) cells));
    curve.paintStep ((float) k / (float) cells, (float) (k + 1) / (float) cells, snapY (c.y));
    proc.setCurve (deck, slot, curve);
    repaint();
}

// The stroke is kept as a height per column and laid over the curve as it was when the mouse went down,
// so going back over a part redraws it and what you see is what is playing
void CurveEditor::drawFreehand (juce::Point<float> s, bool keepLevel)
{
    const auto c = toCurve (s);
    const int col = juce::roundToInt (c.x * (float) (Curve::kColumns - 1));
    if (strokeLast < 0)
    {
        strokeFirst = strokeLast = strokeAt = col;
        stroke[(size_t) col] = c.y;
        return;
    }
    const float from = stroke[(size_t) strokeAt], to = keepLevel ? from : c.y;
    const int way = col >= strokeAt ? 1 : -1, distance = std::abs (col - strokeAt);
    for (int k = 1; k <= distance; ++k)
        stroke[(size_t) (strokeAt + way * k)] = from + (to - from) * (float) k / (float) distance;
    stroke[(size_t) col] = to;
    strokeAt = col;
    strokeFirst = juce::jmin (strokeFirst, col);
    strokeLast = juce::jmax (strokeLast, col);
    auto next = beforeDrag;
    if (next.paintStroke (stroke.data(), Curve::kColumns, strokeFirst, strokeLast))
    {
        curve = next;
        proc.setCurve (deck, slot, curve);
        repaint();
    }
}

void CurveEditor::mouseDown (const juce::MouseEvent& e)
{
    drag = Drag::none;
    const int pt = pointAt (e.position);
    begin();
    if (e.mods.isPopupMenu())
    {
        if (pt >= 0 && curve.removePoint (pt))
            commit();
        else if (pt < 0)
        {
            const int b = bendHandleAt (e.position);
            if (b >= 0) { curve.p[(size_t) b].bend = 0.0f; commit(); }
        }
        hoverPoint = hoverBend = -1;
        return;
    }
    if (drawMode && isCustom())
    {
        drag = Drag::freehand;
        strokeLast = -1;
        drawFreehand (e.position, false);
        return;
    }
    if (drawMode)
    {
        drag = Drag::paint;
        paintCell (e.position);
        return;
    }
    if (pt >= 0) { drag = Drag::point; dragIndex = pt; return; }
    if (const int b = bendHandleAt (e.position); b >= 0)
    {
        drag = Drag::bend;
        dragIndex = b;
        dragStartY = e.position.y;
        dragStartBend = curve.p[(size_t) b].bend;
    }
}

void CurveEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::paint) { paintCell (e.position); return; }
    if (drag == Drag::freehand) { drawFreehand (e.position, e.mods.isShiftDown()); return; }
    if (drag == Drag::point)
    {
        const auto c = toCurve (e.position);
        const bool fine = e.mods.isShiftDown() || e.mods.isAltDown(); // off the grid
        curve.movePoint (dragIndex, fine ? c.x : snapX (c.x), fine ? c.y : snapY (c.y));
    }
    else if (drag == Drag::bend)
    {
        const bool rising = curve.p[(size_t) dragIndex + 1].y > curve.p[(size_t) dragIndex].y;
        const float d = (e.position.y - dragStartY) / 120.0f;
        curve.p[(size_t) dragIndex].bend = juce::jlimit (-1.0f, 1.0f, dragStartBend + (rising ? d : -d));
    }
    else
        return;
    proc.setCurve (deck, slot, curve);
    repaint();
}

void CurveEditor::mouseUp (const juce::MouseEvent&)
{
    if (drag != Drag::none)
        commit();
    drag = Drag::none;
}

void CurveEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (drawMode || e.mods.isPopupMenu() || pointAt (e.position) >= 0)
        return;
    begin();
    const auto c = toCurve (e.position);
    curve.addPoint (snapX (c.x), snapY (c.y));
    commit();
    drag = Drag::none;
}

void CurveEditor::mouseMove (const juce::MouseEvent& e)
{
    const int hp = drawMode ? -1 : pointAt (e.position);
    const int hb = drawMode || hp >= 0 ? -1 : bendHandleAt (e.position);
    if (hp != hoverPoint || hb != hoverBend)
    {
        hoverPoint = hp;
        hoverBend = hb;
        setMouseCursor (hp >= 0 ? juce::MouseCursor::DraggingHandCursor
                                : hb >= 0 ? juce::MouseCursor::UpDownResizeCursor
                                : drawMode ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void CurveEditor::mouseExit (const juce::MouseEvent&) { hoverPoint = hoverBend = -1; repaint(); }

void CurveEditor::update()
{
    const int s = slotNow();
    if (s != slot && drag != Drag::none)
    {
        commit(); // the slot was switched (automation) in the middle of a drag: keep what was drawn
        drag = Drag::none;
    }
    slot = s;
    if (drag == Drag::none)
        curve = proc.getCurve (deck, slot);
    beats = beatsNow();
    active = proc.apvts.getRawParameterValue (deck == deckTime ? P::timeOn : P::volOn)->load() >= 0.5f;
    amount = proc.apvts.getRawParameterValue (deck == deckTime ? P::timeAmt : P::volAmt)->load() * 0.01f;
    auto& m = proc.getMeters();
    playhead = m.phase[deck].load();
    for (size_t i = 0; i < scope.size(); ++i)
        scope[i] = m.scope[deck][i].load();
    repaint();
}

void CurveEditor::paint (juce::Graphics& g)
{
    g.setColour (colours::bg);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
    const auto r = plot();

    // ---- output level around the cycle
    juce::Path wave;
    wave.startNewSubPath (r.getX(), r.getBottom());
    for (size_t i = 0; i < scope.size(); ++i)
    {
        const float h = juce::jlimit (0.0f, 1.0f, (gainToDb (scope[i], -48.0f) + 48.0f) / 48.0f) * r.getHeight() * 0.9f;
        wave.lineTo (r.getX() + ((float) i + 0.5f) / (float) scope.size() * r.getWidth(), r.getBottom() - h);
    }
    wave.lineTo (r.getRight(), r.getBottom());
    wave.closeSubPath();
    g.setColour (colours::panel.brighter (0.12f));
    g.fillPath (wave);

    // ---- grid: beats strong, the drawing grid faint
    g.setFont (font (10.0f));
    if (grid > 0)
        for (int i = 0; i <= grid; ++i)
        {
            g.setColour (colours::panelEdge.withAlpha (0.55f));
            g.drawVerticalLine (juce::roundToInt (r.getX() + r.getWidth() * (float) i / (float) grid), r.getY(), r.getBottom());
        }
    const int nb = beats < 1.5 ? 4 : juce::roundToInt (beats);
    for (int i = 0; i <= nb; ++i)
    {
        const float x = r.getX() + r.getWidth() * (float) i / (float) nb;
        g.setColour (colours::dimText.withAlpha (0.35f));
        g.drawVerticalLine (juce::roundToInt (x), r.getY(), r.getBottom());
        if (i == nb) break;
        g.setColour (colours::dimText);
        const juce::String t = beats < 1.5 ? juce::String (i + 1) + "/4" : juce::String (i + 1);
        g.drawText (t, juce::Rectangle<float> (x + 3.0f, r.getBottom() + 3.0f, 40.0f, 12.0f), juce::Justification::centredLeft);
    }
    for (int i = 0; i <= 4; ++i)
    {
        const float y = r.getBottom() - r.getHeight() * (float) i / 4.0f;
        g.setColour (colours::panelEdge);
        g.drawHorizontalLine (juce::roundToInt (y), r.getX(), r.getRight());
        juce::String t;
        if (deck == deckTime)
        {
            const double back = beats * i / 4.0 * (double) amount;
            t = i == 0 ? juce::String ("NOW") : "-" + juce::String (back, std::abs (back - std::round (back)) < 0.005 ? 0 : 2);
            if (i > 0 && std::abs (back - std::round (back)) < 0.005) t = "-" + juce::String (juce::roundToInt (back));
        }
        else
            t = juce::String (juce::roundToInt (100.0f * (1.0f - amount * (1.0f - (float) i / 4.0f)))) + " %";
        g.setColour (colours::dimText);
        g.drawText (t, juce::Rectangle<float> (0.0f, y - 6.0f, r.getX() - 6.0f, 12.0f), juce::Justification::centredRight);
    }

    // ---- the curve
    if (deck == deckVolume)
    {
        juce::Path fill;
        fill.startNewSubPath (r.getX(), r.getBottom());
        for (int i = 0; i < curve.n - 1; ++i)
        {
            const auto& a = curve.p[(size_t) i];
            const auto& b = curve.p[(size_t) i + 1];
            const double e = bendExponent (a.bend);
            for (int k = 0; k <= 16; ++k)
            {
                const double x = (double) a.x + ((double) b.x - (double) a.x) * k / 16.0;
                fill.lineTo (toScreen (x, k == 0 ? (double) a.y : k == 16 ? (double) b.y : curve.valueIn (i, x, e)));
            }
        }
        fill.lineTo (r.getRight(), r.getBottom());
        fill.closeSubPath();
        g.setColour ((active ? colours::accent : colours::dimText).withAlpha (0.13f));
        g.fillPath (fill);
        g.setColour (active ? colours::accent : colours::dimText);
        strokeCurve (g, curve, r, 2.0f);
    }
    else
        for (int i = 0; i < curve.n - 1; ++i)
        {
            const auto& a = curve.p[(size_t) i];
            const auto& b = curve.p[(size_t) i + 1];
            const auto pa = toScreen (a.x, a.y), pb = toScreen (b.x, b.y);
            const double w = (double) b.x - (double) a.x;
            if (w < 1.0e-5)   // a jump: heard as a cut, not as a speed
            {
                const float dash[2] = { 3.0f, 3.0f };
                g.setColour (colours::dimText.withAlpha (0.7f));
                g.drawDashedLine ({ pa, pb }, dash, 2, 1.0f);
                continue;
            }
            const int steps = sameValue (a.bend, 0.0f) ? 1 : 24;
            const double e = bendExponent (a.bend);
            auto from = pa;
            double yFrom = a.y;
            for (int k = 1; k <= steps; ++k)
            {
                const double x = (double) a.x + w * k / steps;
                const double y = k == steps ? (double) b.y : curve.valueIn (i, x, e);
                const auto to = toScreen (x, y);
                g.setColour (active ? speedColour (1.0 - (y - yFrom) / (w / steps) * (double) amount) : colours::dimText);
                g.drawLine ({ from, to }, 2.4f);
                from = to;
                yFrom = y;
            }
        }

    // ---- handles
    if (! drawMode)
    {
        for (int i = 0; i < curve.n - 1; ++i)
        {
            const auto h = bendHandle (i);
            if (h.x < 0.0f) continue;
            const float d = i == hoverBend || (drag == Drag::bend && i == dragIndex) ? 9.0f : 6.0f;
            g.setColour (colours::bg);
            g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (h));
            g.setColour (colours::dimText);
            g.drawEllipse (juce::Rectangle<float> (d, d).withCentre (h), 1.2f);
        }
        for (int i = 0; i < curve.n; ++i)
        {
            const bool hot = i == hoverPoint || (drag == Drag::point && i == dragIndex);
            const float d = hot ? 11.0f : 7.0f;
            g.setColour (hot ? colours::accent : colours::text);
            g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (toScreen (curve.p[(size_t) i].x, curve.p[(size_t) i].y)));
        }
    }

    // ---- an empty custom curve says what to do
    if (isCustom() && drawMode && drag == Drag::none && curve == factoryCurve (deck, slot))
    {
        const auto box = r.withSizeKeepingCentre (r.getWidth(), 50.0f);
        g.setColour (colours::text);
        g.setFont (font (17.0f, true));
        g.drawText ("Draw your time curve here", box.withHeight (24.0f), juce::Justification::centred);
        g.setColour (colours::dimText);
        g.setFont (font (12.5f));
        g.drawText ("level = normal speed,  going up = slower, then reverse,  going down = faster.  Hold shift for a level line",
                    box.withTrimmedTop (28.0f), juce::Justification::centred);
    }

    // ---- playhead, with the value under it
    const auto here = toScreen (playhead, curve.eval (playhead));
    g.setColour (colours::text.withAlpha (0.55f));
    g.drawVerticalLine (juce::roundToInt (here.x), r.getY(), r.getBottom());
    if (active)
    {
        g.setColour (colours::text);
        g.drawEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (here), 1.5f);
    }

    // ---- the speed of the segment being edited
    const int seg = drag == Drag::point ? juce::jmax (0, dragIndex - 1) : hoverPoint > 0 ? hoverPoint - 1 : hoverBend;
    if (deck == deckTime && seg >= 0 && seg < curve.n - 1)
    {
        const auto& a = curve.p[(size_t) seg];
        const auto& b = curve.p[(size_t) seg + 1];
        if (b.x - a.x > 1.0e-4f)
        {
            const double sp = 1.0 - ((double) b.y - (double) a.y) / ((double) b.x - (double) a.x) * (double) amount;
            const auto mid = toScreen (((double) a.x + (double) b.x) * 0.5, curve.eval (((double) a.x + (double) b.x) * 0.5));
            auto tag = juce::Rectangle<float> (92.0f, 20.0f).withCentre ({ mid.x, mid.y - 20.0f }).constrainedWithin (r);
            g.setColour (colours::panel);
            g.fillRoundedRectangle (tag, 10.0f);
            g.setColour (colours::panelEdge.brighter (0.3f));
            g.drawRoundedRectangle (tag, 10.0f, 1.0f);
            g.setColour (colours::text);
            g.setFont (font (11.0f, true));
            g.drawText (speedText (sp), tag, juce::Justification::centred);
        }
    }
}

//==============================================================================
SlotGrid::SlotGrid (T8meProcessor& p, int d, int cols) : proc (p), deck (d), columns (cols)
{
    setTooltip ("Click a curve to play it. A dot marks curves you have changed");
    update();
}

juce::Rectangle<int> SlotGrid::cell (int i) const
{
    const int rows = kSlots / columns, gap = 5;
    const int w = (getWidth() - gap * (columns - 1)) / columns, h = (getHeight() - gap * (rows - 1)) / rows;
    return { (i % columns) * (w + gap), (i / columns) * (h + gap), w, h };
}

void SlotGrid::update()
{
    const int w = deck == deckTime && customOn (proc) ? kCustomSlot : paramIndex (proc, deck == deckTime ? P::timeSlot : P::volSlot), pl = proc.getMeters().activeSlot[deck].load();
    bool changed = w != wanted || pl != playing;
    wanted = w;
    playing = pl;
    for (int i = 0; i < kSlots; ++i)
        if (const auto c = proc.getCurve (deck, i); c != shown[(size_t) i]) { shown[(size_t) i] = c; changed = true; }
    if (wanted != playing && ++blinkCount >= 5) { blinkCount = 0; blink = ! blink; changed = true; }
    if (changed)
        repaint();
}

void SlotGrid::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < kSlots; ++i)
        if (cell (i).contains (e.getPosition()))
            selectSlot (proc, deck, i); // also leaves the custom curve
    update();
}

void SlotGrid::paint (juce::Graphics& g)
{
    for (int i = 0; i < kSlots; ++i)
    {
        const auto r = cell (i).toFloat().reduced (0.5f);
        const bool on = i == wanted;
        const bool waiting = on && wanted != playing && blink; // blinks until Snap lets it in
        g.setColour (colours::bg);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (on ? colours::accent.withAlpha (waiting ? 0.35f : 1.0f) : colours::panelEdge);
        g.drawRoundedRectangle (r, 5.0f, on ? 1.6f : 1.0f);

        auto inner = r.reduced (6.0f, 5.0f);
        const auto caption = inner.removeFromBottom (12.0f);
        inner.removeFromBottom (4.0f);
        g.setColour (on ? colours::accent : colours::dimText);
        strokeCurve (g, shown[(size_t) i], inner, 1.4f);
        g.setColour (on ? colours::text : colours::dimText);
        g.setFont (font (10.0f, on));
        g.drawFittedText (factoryCurves (deck)[(size_t) i].name, caption.toNearestInt(), juce::Justification::centred, 1, 0.75f);
        if (shown[(size_t) i] != factoryCurves (deck)[(size_t) i].curve)
        {
            g.setColour (colours::accent);
            g.fillEllipse (r.getRight() - 9.0f, r.getY() + 4.0f, 5.0f, 5.0f);
        }
    }
}

//==============================================================================
PadButton::PadButton (T8meProcessor& p, const char* id, const juce::String& t, const juce::String& s)
    : param (*p.apvts.getParameter (id)), title (t), subtitle (s)
{
    setTooltip (t + ": hold to play. Right-click or shift-click to keep it on");
}

PadButton::~PadButton()
{
    if (held) set (false); // the window was closed with the mouse down
}

void PadButton::set (bool b)
{
    setParamGesture (param, b ? 1.0f : 0.0f);
    update();
}

void PadButton::mouseDown (const juce::MouseEvent& e)
{
    const bool latchClick = e.mods.isPopupMenu() || e.mods.isShiftDown();
    if (latched || (latchClick && on)) { latched = false; set (false); return; }
    latched = latchClick;
    held = ! latchClick;
    set (true);
}

void PadButton::mouseUp (const juce::MouseEvent&)
{
    if (held) { held = false; set (false); }
}

void PadButton::update()
{
    const bool b = param.getValue() >= 0.5f;
    if (! b) latched = false;
    if (b != on) { on = b; repaint(); }
}

void PadButton::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (on ? colours::accent : isMouseOver() ? colours::panel.brighter (0.1f) : colours::bg);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (on ? colours::accent : colours::panelEdge.brighter (0.2f));
    g.drawRoundedRectangle (r, 8.0f, 1.2f);
    g.setColour (on ? colours::bg : colours::text);
    g.setFont (font (17.0f, true));
    g.drawText (title, r.withTrimmedBottom (18.0f), juce::Justification::centred);
    g.setColour (on ? colours::bg.withAlpha (0.8f) : colours::dimText);
    g.setFont (font (11.0f));
    g.drawText (subtitle, r.withTrimmedTop (24.0f), juce::Justification::centred);
}

//==============================================================================
void MeterPanel::Ballistic::push (float v, float fallPerFrame)
{
    value = juce::jmax (v, value - fallPerFrame);
    if (v >= hold) { hold = v; holdFrames = 45; }
    else if (--holdFrames < 0) hold = juce::jmax (value, hold - fallPerFrame);
}

MeterPanel::MeterPanel (T8meProcessor& p) : proc (p) {}

void MeterPanel::update()
{
    auto& m = proc.getMeters();
    inPk.push (gainToDb (EngineMeters::consume (m.inPeak)), 1.5f);
    outPk.push (gainToDb (EngineMeters::consume (m.outPeak)), 1.5f);
    speed = m.speed.load(); delay = m.delayBeats.load(); gain = m.gain.load(); bpm = m.bpm.load(); beat = m.beat.load();
    repaint();
}

void MeterPanel::drawVBar (juce::Graphics& g, juce::Rectangle<float> r, float db, float holdDb, const juce::String& caption)
{
    g.setColour (colours::dimText);
    g.setFont (font (10.0f, true));
    g.drawText (caption, r.removeFromBottom (16.0f), juce::Justification::centred);
    g.setColour (colours::bg);
    g.fillRoundedRectangle (r, 3.0f);
    auto prop = [] (float v) { return juce::jlimit (0.0f, 1.0f, (v + 48.0f) / 48.0f); };
    const auto bar = r.reduced (2.0f);
    juce::ColourGradient grad (colours::accent2, 0.0f, bar.getBottom(), colours::gr, 0.0f, bar.getY(), false);
    grad.addColour (0.85, colours::accent);
    g.setGradientFill (grad);
    g.fillRect (bar.withTrimmedTop (bar.getHeight() * (1.0f - prop (db))));
    if (holdDb > -48.0f)
    {
        g.setColour (colours::text);
        g.fillRect (bar.getX(), bar.getBottom() - bar.getHeight() * prop (holdDb) - 1.0f, bar.getWidth(), 2.0f);
    }
}

void MeterPanel::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (r, 8.0f, 1.0f);
    g.setColour (colours::text);
    g.setFont (font (13.0f, true));
    g.drawText ("METERS", getLocalBounds().reduced (12, 0).removeFromTop (30), juce::Justification::centredLeft);

    auto area = getLocalBounds().toFloat().reduced (10.0f).withTrimmedTop (26.0f);
    auto n = area.removeFromBottom (172.0f);
    drawVBar (g, area.removeFromLeft (area.getWidth() * 0.5f).reduced (5.0f, 0.0f), inPk.value, inPk.hold, "IN");
    drawVBar (g, area.reduced (5.0f, 0.0f), outPk.value, outPk.hold, "OUT");

    auto row = [&] (const juce::String& name, const juce::String& value, juce::Colour c, float size)
    {
        const auto rr = n.removeFromTop (size + 11.0f);
        g.setColour (colours::dimText);
        g.setFont (font (12.0f));
        g.drawText (name, rr, juce::Justification::centredLeft);
        g.setColour (c);
        g.setFont (font (size, true));
        g.drawText (value, rr, juce::Justification::centredRight);
    };
    n.removeFromTop (6.0f);
    const bool still = std::abs (speed) < 0.02f;
    row ("Speed", still ? juce::String ("0.00x") : juce::String (speed, 2) + "x", speedColour (speed), 26.0f);
    row ("Behind", delay < 0.005f ? juce::String ("live") : juce::String (delay, 2) + (delay < 1.995f && delay >= 0.995f ? " beat" : " beats"), colours::text, 16.0f);
    const float db = gainToDb (gain);
    row ("Volume", db < -60.0f ? juce::String ("silent") : juce::String (std::abs (db) < 0.05f ? 0.0f : db, 1) + " dB", colours::text, 16.0f);
    row ("Tempo", juce::String (bpm, 1) + " BPM", colours::text, 16.0f);
    row ("Beat", juce::String ((int) std::floor (beat) + 1), colours::text, 16.0f);
}
} // namespace t8me::ui

//==============================================================================
using namespace t8me::ui;

T8meEditor::DeckPage::DeckPage (T8meProcessor& p, int d)
    : deck (d),
      curveSec (p.apvts, d == t8me::deckTime ? "TIME CURVE" : "VOLUME CURVE", d == t8me::deckTime ? P::timeOn : P::volOn, 1),
      slotSec (p.apvts, "CURVES", nullptr, 1),
      knobSec (p.apvts, d == t8me::deckTime ? "TIME" : "VOLUME", nullptr, d == t8me::deckTime ? 3 : 4),
      editor (p, d),
      slots (p, d, 8),
      proc (p)
{
    if (deck == t8me::deckTime)
    {
        knobSec.addKnob (p.apvts, P::timeLen, "Length");
        knobSec.addKnob (p.apvts, P::timeAmt, "Amount");
        knobSec.addKnob (p.apvts, P::timeFade, "Crossfade");
    }
    else
    {
        knobSec.addKnob (p.apvts, P::volLen, "Length");
        knobSec.addKnob (p.apvts, P::volAmt, "Amount");
        knobSec.addKnob (p.apvts, P::volAtk, "Attack");
        knobSec.addKnob (p.apvts, P::volRel, "Release");
    }
    for (auto* c : std::initializer_list<juce::Component*> { &curveSec, &slotSec, &knobSec, &editor, &slots,
                                                             &drawButton, &undoButton, &clearButton, &restoreButton, &gridBox })
        addAndMakeVisible (c);

    if (deck == t8me::deckTime)
    {
        addAndMakeVisible (customButton);
        setUpCustomButton (p, customButton, customAttachment);
        customButton.onClick = [this] { update(); };
    }
    drawButton.getProperties().set ("accentToggle", true);
    drawButton.setTooltip ("Drag across the curve to draw steps, one grid cell at a time");
    drawButton.onClick = [this] { editor.setDrawMode (drawButton.getToggleState()); };
    undoButton.setTooltip ("Undo the last change to a curve on this page");
    undoButton.onClick = [this] { editor.undo(); };
    clearButton.setTooltip (deck == t8me::deckTime ? "Flat line: normal playback" : "Flat line: full volume");
    clearButton.onClick = [this] { editor.clearCurve(); };
    restoreButton.setTooltip ("Bring back this slot's factory curve");
    restoreButton.onClick = [this] { editor.restoreFactory(); };
    int id = 1;
    for (int g : { 0, 4, 8, 12, 16, 24, 32, 64 })
        gridBox.addItem (g == 0 ? juce::String ("Grid off") : "Grid " + juce::String (g), id++);
    gridBox.setSelectedId (5, juce::dontSendNotification);
    gridBox.setTooltip ("How many parts the cycle is divided into for drawing. Hold shift to drag off the grid");
    gridBox.onChange = [this] { const int v[] = { 0, 4, 8, 12, 16, 24, 32, 64 }; editor.setGrid (v[juce::jlimit (0, 7, gridBox.getSelectedId() - 1)]); };
}

void T8meEditor::DeckPage::resized()
{
    auto a = getLocalBounds();
    curveSec.setBounds (a.removeFromTop (374));
    editor.setBounds (curveSec.getBounds().reduced (8).withTrimmedTop (26));
    auto tools = curveSec.getBounds().removeFromTop (32).withTrimmedRight (40).withTrimmedTop (5).withHeight (22);
    restoreButton.setBounds (tools.removeFromRight (66)); tools.removeFromRight (6);
    clearButton.setBounds (tools.removeFromRight (54));   tools.removeFromRight (6);
    undoButton.setBounds (tools.removeFromRight (54));    tools.removeFromRight (6);
    gridBox.setBounds (tools.removeFromRight (92));       tools.removeFromRight (6);
    drawButton.setBounds (tools.removeFromRight (64));    tools.removeFromRight (6);
    if (deck == t8me::deckTime)
        customButton.setBounds (tools.removeFromRight (126));
    a.removeFromTop (10);
    knobSec.setBounds (a.removeFromRight (276));
    a.removeFromRight (10);
    slotSec.setBounds (a);
    slots.setBounds (slotSec.getBounds().reduced (8).withTrimmedTop (24));
}

void T8meEditor::DeckPage::update()
{
    editor.update();
    slots.update();
    if (editor.isCustom() != custom)   // by the button, a slot, a preset, automation or undo
    {
        custom = editor.isCustom();
        drawButton.setToggleState (custom, juce::dontSendNotification);   // ready to draw at once
        drawButton.setTooltip (custom ? "On: drag to draw freehand (shift keeps it level). Off: move, bend, add and delete points"
                                      : "Drag across the curve to draw steps, one grid cell at a time");
        editor.setDrawMode (custom);
    }
    if (deck == t8me::deckTime)
        blinkCustomButton (proc, customButton);
    restoreButton.setEnabled (! custom);   // nothing to restore: the custom curve is all yours
    undoButton.setEnabled (editor.canUndo());
}

T8meEditor::PerformPage::PerformPage (T8meProcessor& p)
    : padSec (p.apvts, "PADS  (hold to play, right-click to keep on)", nullptr, 1),
      setSec (p.apvts, "PAD SETTINGS", nullptr, 2),
      timeSec (p.apvts, "TIME CURVES", P::timeOn, 1),
      volSec (p.apvts, "VOLUME CURVES", P::volOn, 1),
      timeSlots (p, t8me::deckTime, 4),
      volSlots (p, t8me::deckVolume, 4),
      proc (p)
{
    setSec.addKnob (p.apvts, P::snap, "Snap");
    setSec.addKnob (p.apvts, P::stopTime, "Stop Time");
    setSec.addKnob (p.apvts, P::stutLen, "Stutter Size");
    setSec.addKnob (p.apvts, P::gateLen, "Gate Size");
    for (auto* c : std::initializer_list<juce::Component*> { &padSec, &setSec, &timeSec, &volSec, &timeSlots, &volSlots, &customButton })
        addAndMakeVisible (c);
    setUpCustomButton (p, customButton, customAttachment);
    struct Info { const char *id, *title, *sub; };
    for (const auto& i : { Info { P::padStop, "TAPE STOP", "slows to a halt" }, Info { P::padRev, "REVERSE", "plays backwards" },
                           Info { P::padHalf, "HALF SPEED", "an octave down" }, Info { P::padStut, "STUTTER", "repeats a slice" },
                           Info { P::padGate, "GATE", "chops the volume" }, Info { P::padMute, "MUTE", "silence" } })
    {
        pads.push_back (std::make_unique<PadButton> (p, i.id, i.title, i.sub));
        addAndMakeVisible (*pads.back());
    }
}

void T8meEditor::PerformPage::resized()
{
    auto a = getLocalBounds();
    auto top = a.removeFromTop (270);
    setSec.setBounds (top.removeFromRight (276));
    top.removeFromRight (10);
    padSec.setBounds (top);
    const auto p = padSec.getBounds().reduced (10).withTrimmedTop (24);
    const int w = (p.getWidth() - 16) / 3, h = (p.getHeight() - 8) / 2;
    for (int i = 0; i < (int) pads.size(); ++i)
        pads[(size_t) i]->setBounds (p.getX() + (i % 3) * (w + 8), p.getY() + (i / 3) * (h + 8), w, h);
    a.removeFromTop (10);
    timeSec.setBounds (a.removeFromLeft ((a.getWidth() - 10) / 2));
    a.removeFromLeft (10);
    volSec.setBounds (a);
    timeSlots.setBounds (timeSec.getBounds().reduced (8).withTrimmedTop (24));
    volSlots.setBounds (volSec.getBounds().reduced (8).withTrimmedTop (24));
    customButton.setBounds (timeSec.getBounds().removeFromTop (32).withTrimmedRight (40).withTrimmedTop (5).withHeight (22).removeFromRight (126));
}

void T8meEditor::PerformPage::update()
{
    for (auto& p : pads) p->update();
    timeSlots.update();
    volSlots.update();
    blinkCustomButton (proc, customButton);
}

//==============================================================================
T8meEditor::T8meEditor (T8meProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      timePage (p, t8me::deckTime), volumePage (p, t8me::deckVolume), performPage (p),
      meters (p), levels (p.apvts, "LEVELS", nullptr, 3)
{
    setLookAndFeel (&lnf);
    levels.addKnob (p.apvts, P::inGain, "Input");
    levels.addKnob (p.apvts, P::mix, "Mix");
    levels.addKnob (p.apvts, P::outGain, "Output");

    for (auto* pg : std::initializer_list<juce::Component*> { &timePage, &volumePage, &performPage })
        content.addChildComponent (pg);
    content.addAndMakeVisible (meters);
    content.addAndMakeVisible (levels);

    const char* names[3] = { "TIME", "VOLUME", "PERFORM" };
    for (int i = 0; i < 3; ++i)
    {
        tabs[i].setButtonText (names[i]);
        tabs[i].getProperties().set ("accentToggle", true);
        tabs[i].setRadioGroupId (1001, juce::dontSendNotification);
        tabs[i].onClick = [this, i] { if (tabs[i].getToggleState()) showPage (i); };
        content.addAndMakeVisible (tabs[i]);
    }

    const auto& presets = P::factoryPresets();
    for (int group = 0; group < P::kPresetGroups; ++group)
    {
        presetBox.addSectionHeading (P::presetGroupNames[group]);
        for (int i = 0; i < (int) presets.size(); ++i)
            if (presets[(size_t) i].group == group)
                presetBox.addItem (presets[(size_t) i].name, i + 1);
    }
    presetBox.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this] { if (const int i = presetBox.getSelectedId() - 1; i >= 0) proc.setCurrentProgram (i); };
    content.addAndMakeVisible (presetBox);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, P::bypass, bypassButton);
    content.addAndMakeVisible (bypassButton);
    addAndMakeVisible (content);

    logo1x = juce::ImageCache::getFromMemory (BinaryData::logo_1x_png, BinaryData::logo_1x_pngSize);
    logo2x = juce::ImageCache::getFromMemory (BinaryData::logo_2x_png, BinaryData::logo_2x_pngSize);
    setResizable (true, true);
    setResizeLimits (kBaseW * 2 / 3, kBaseH * 2 / 3, kBaseW * 2, kBaseH * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) kBaseW / (double) kBaseH);
    setSize (kBaseW, kBaseH);
    showPage (proc.uiPage.load());
    startTimerHz (30);
}

T8meEditor::~T8meEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void T8meEditor::showPage (int page)
{
    page = juce::jlimit (0, 2, page);
    proc.uiPage.store (page);
    timePage.setVisible (page == 0);
    volumePage.setVisible (page == 1);
    performPage.setVisible (page == 2);
    for (int i = 0; i < 3; ++i)
        tabs[i].setToggleState (i == page, juce::dontSendNotification);
}

void T8meEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);
    g.addTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kBaseW));
    const float midY = 12.0f + kHeaderH * 0.5f;
    const auto bold = font (22.0f, true), light = font (22.0f);
    float x = 18.0f;
    auto word = [&] (const char* t, const juce::Font& f, juce::Colour c)
    {
        const float w = juce::GlyphArrangement::getStringWidth (f, t);
        g.setColour (c);
        g.setFont (f);
        g.drawText (t, juce::Rectangle<float> (x, midY - 15.0f, w + 4.0f, 30.0f), juce::Justification::centredLeft);
        x += w;
    };
    word ("T", bold, colours::text);
    word ("8", light, colours::accent);
    word ("ME", bold, colours::text);
    const auto& logo = g.getInternalContext().getPhysicalPixelScaleFactor() >= 1.5f ? logo2x : logo1x;
    if (logo1x.isValid() && logo.isValid())
    {
        const float h = (float) kHeaderH - 4.0f, w = h * (float) logo1x.getWidth() / (float) logo1x.getHeight();
        g.setColour (colours::text);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (logo, juce::Rectangle<float> (x + 15.0f, midY - h * 0.5f, w, h), juce::RectanglePlacement::stretchToFit, true);
    }
}

void T8meEditor::resized()
{
    content.setBounds (0, 0, kBaseW, kBaseH);
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kBaseW));
    auto r = juce::Rectangle<int> (0, 0, kBaseW, kBaseH).reduced (12);
    auto header = r.removeFromTop (kHeaderH);
    const int tabY = header.getCentreY() - 12;
    for (int i = 0; i < 3; ++i)
        tabs[i].setBounds (250 + i * 104, tabY, 96, 24);
    bypassButton.setBounds (header.removeFromRight (90).withSizeKeepingCentre (90, 26));
    header.removeFromRight (10);
    presetBox.setBounds (header.removeFromRight (220).withSizeKeepingCentre (220, 26));
    r.removeFromTop (6);
    auto right = r.removeFromRight (250);
    levels.setBounds (right.removeFromBottom (150));
    right.removeFromBottom (10);
    meters.setBounds (right);
    r.removeFromRight (10);
    timePage.setBounds (r);
    volumePage.setBounds (r);
    performPage.setBounds (r);
}

void T8meEditor::timerCallback()
{
    meters.update();
    if (timePage.isVisible())    timePage.update();
    if (volumePage.isVisible())  volumePage.update();
    if (performPage.isVisible()) performPage.update();
    const int id = proc.getCurrentProgram() + 1;
    if (presetBox.getSelectedId() != id)
        presetBox.setSelectedId (id, juce::dontSendNotification);
}
