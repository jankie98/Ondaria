/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "DeviceVisualiser.h"
#include "Theme.h"
#include "devices/GuitarDevices.h"
#include "session/ParameterEdit.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    /** Il motore sta elaborando questo device? Vero finche' il contatore si muove. */
    class Activity
    {
    public:
        bool update (juce::uint32 count)
        {
            const auto now = juce::Time::getMillisecondCounter();

            if (count != last)
            {
                last = count;
                lastChange = now;
                seen = true;
            }

            return seen && now - lastChange < 400;
        }

    private:
        juce::uint32 last = 0, lastChange = 0;
        bool seen = false;
    };

    juce::String dbText (float db)
    {
        return db <= -99.0f ? juce::String ("-inf dB") : juce::String (db, 1) + " dB";
    }
}

//==============================================================================
/** Meter di ingresso e uscita, con il picco piu' alto e la spia di clip. */
class GainVisualiser final : public DeviceVisualiser
{
public:
    GainVisualiser (devices::GainDevice& d, juce::Colour c) : DeviceVisualiser (c), device (d)
    {
        setTooltip ("Livello in ingresso e in uscita. Clic per azzerare il picco e la spia CLIP");
    }

    void refresh() override
    {
        const bool changedIn = in.update (device.inputPeak.take(), device.inputClipped.load());
        const bool changedOut = out.update (device.outputPeak.take(), device.outputClipped.load());

        if (changedIn || changedOut)
            repaint();
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        device.inputClipped = false;
        device.outputClipped = false;
        in.highest = out.highest = -100.0f;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        paintBackground (g);
        auto r = plotArea().reduced (2.0f, 0.0f);
        const float rowHeight = juce::jmin (46.0f, (r.getHeight() - 20.0f) / 2.0f);
        auto block = r.withSizeKeepingCentre (r.getWidth(), rowHeight * 2.0f + 16.0f);

        drawMeter (g, block.removeFromTop (rowHeight), "Ingresso", in);
        drawMeter (g, block.removeFromTop (rowHeight), "Uscita", out);

        g.setFont (fonts::mono (9.0f));

        for (int db : { -48, -36, -24, -12, 0 })
        {
            const float x = block.getX() + block.getWidth() * proportion ((float) db);
            g.setColour (colours::outline);
            g.fillRect (x, block.getY() - 6.0f, 1.0f, 4.0f);
            g.setColour (colours::textDim);
            g.drawText (juce::String (db), juce::Rectangle<float> (x - 14.0f, block.getY(), 28.0f, 11.0f), juce::Justification::centred);
        }
    }

private:
    struct Level
    {
        float db = -100.0f, highest = -100.0f;
        bool clipped = false;

        bool update (float peak, bool nowClipped)
        {
            const float now = juce::Decibels::gainToDecibels (peak, -100.0f);
            const float next = now > db ? now : juce::jmax (-100.0f, db - 1.6f);
            const bool changed = ! juce::approximatelyEqual (next, db) || now > highest || nowClipped != clipped;
            db = next;
            highest = juce::jmax (highest, now);
            clipped = nowClipped;
            return changed;
        }
    };

    /** Stessa scala dei meter del mixer: da -60 a +6 dB. */
    static float proportion (float db)      { return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f); }

    static void drawMeter (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& name, const Level& level)
    {
        auto labels = r.removeFromTop (juce::jmin (18.0f, r.getHeight() - 9.0f));
        auto bar = r.removeFromTop (9.0f);

        g.setColour (colours::textDim);
        g.setFont (fonts::ui (9.5f, fonts::Weight::medium));
        g.drawText (name, labels, juce::Justification::centredLeft);

        if (level.clipped)
        {
            auto lamp = labels.removeFromRight (30.0f).withSizeKeepingCentre (30.0f, 12.0f);
            labels.removeFromRight (5.0f);
            g.setColour (colours::record);
            g.fillRoundedRectangle (lamp, 3.0f);
            g.setColour (colours::ink);
            g.setFont (fonts::ui (8.5f, fonts::Weight::semibold));
            g.drawText ("CLIP", lamp, juce::Justification::centred);
        }

        g.setColour (level.clipped ? colours::record : colours::textMid);
        g.setFont (fonts::mono (10.0f));
        g.drawText (dbText (level.highest), labels, juce::Justification::centredRight);

        g.setColour (colours::panelLight);
        g.fillRoundedRectangle (bar, 3.0f);

        const float filled = bar.getWidth() * proportion (level.db);

        if (filled > 0.5f)
        {
            juce::Graphics::ScopedSaveState s (g);
            juce::Path shape;
            shape.addRoundedRectangle (bar, 3.0f);
            g.reduceClipRegion (shape);

            auto zone = [&] (float from, float to, juce::Colour c)
            {
                const float x1 = bar.getWidth() * proportion (from), x2 = juce::jmin (filled, bar.getWidth() * proportion (to));

                if (x2 > x1)
                {
                    g.setColour (c);
                    g.fillRect (bar.getX() + x1, bar.getY(), x2 - x1, bar.getHeight());
                }
            };

            zone (-60.0f, -6.0f, colours::play);
            zone (-6.0f, 0.0f, colours::warning);
            zone (0.0f, 6.0f, colours::record);
        }

        if (level.highest > -60.0f)
        {
            g.setColour (colours::text);
            g.fillRect (juce::jmin (bar.getRight() - 1.5f, bar.getX() + bar.getWidth() * proportion (level.highest)), bar.getY(), 1.5f, bar.getHeight());
        }
    }

    devices::GainDevice& device;
    Level in, out;
};

//==============================================================================
/** Accordatore: nota, scostamento in cent e corda piu' vicina dell'accordatura standard. */
class TunerVisualiser final : public DeviceVisualiser
{
public:
    TunerVisualiser (devices::TunerDevice& d, juce::Colour c) : DeviceVisualiser (c), device (d)
    {
        setTooltip ("Suona una corda alla volta. Verde: accordata entro 5 cent");
    }

    void refresh() override
    {
        // L'analisi basta farla una quindicina di volte al secondo
        if (++tick % 2 != 0)
            return;

        const auto now = juce::Time::getMillisecondCounter();
        const bool running = activity.update (device.getBlockCount());

        if (auto r = running ? device.tracker.analyse() : std::nullopt)
        {
            const auto n = dsp::Note::fromFrequency (r->frequency, device.getReference());

            // Una nota nuova deve ripetersi prima di comparire: cosi' il plettro non fa sfarfallare
            if (n.midi != candidate)
            {
                candidate = n.midi;
                repeats = 0;
            }
            else
            {
                ++repeats;
            }

            if (note && note->midi == n.midi)
            {
                note->cents += 0.35f * (n.cents - note->cents);
                frequency += 0.35 * (r->frequency - frequency);
            }
            else if (repeats >= 1)
            {
                note = n;
                frequency = r->frequency;
            }

            lastHeard = now;
            faded = false;
            repaint();
        }
        else if (note)
        {
            // La nota resta leggibile un attimo dopo che la corda si e' spenta
            if (now - lastHeard > 2500)
            {
                note.reset();
                repaint();
            }
            else if (! faded && now - lastHeard > 300)
            {
                faded = true;
                repaint();
            }
        }

        if (running != wasRunning)
        {
            wasRunning = running;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        paintBackground (g);
        auto r = plotArea().reduced (2.0f, 1.0f);
        const bool inTune = note && std::abs (note->cents) <= 5.0f;
        const auto main = (! note ? colours::textDim : inTune ? colours::play : colours::warning).withAlpha (faded ? 0.5f : 1.0f);

        auto strings = r.removeFromBottom (20.0f);
        r.removeFromBottom (6.0f);
        auto scale = r.removeFromBottom (22.0f);

        if (note)
        {
            auto top = r.withHeight (12.0f);
            g.setFont (fonts::mono (10.0f));
            g.setColour (colours::textMid);
            g.drawText (juce::String (frequency, 1) + " Hz", top, juce::Justification::centredLeft);
            const int cents = juce::roundToInt (note->cents);
            g.setColour (main);
            g.drawText ((cents > 0 ? "+" : "") + juce::String (cents) + " cent", top, juce::Justification::centredRight);

            static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const juce::String name (names[((note->midi % 12) + 12) % 12]);
            const auto bigFont = fonts::ui (juce::jmin (54.0f, r.getHeight() + 4.0f), fonts::Weight::semibold);
            const auto smallFont = fonts::ui (17.0f, fonts::Weight::semibold);
            const juce::String octave (note->midi / 12 - 1);
            const float w = juce::GlyphArrangement::getStringWidth (bigFont, name);
            const float x = r.getCentreX() - w / 2.0f;

            g.setFont (bigFont);
            g.drawText (name, juce::Rectangle<float> (x - 2.0f, r.getY(), w + 4.0f, r.getHeight()), juce::Justification::centred, false);
            g.setFont (smallFont);
            g.setColour (colours::textDim);
            g.drawText (octave, juce::Rectangle<float> (x + w + 3.0f, r.getBottom() - 24.0f, 24.0f, 18.0f), juce::Justification::centredLeft, false);
        }
        else
        {
            g.setColour (colours::textDim);
            g.setFont (fonts::ui (11.5f));
            g.drawFittedText (wasRunning ? "Suona una corda" : juce::String::fromUTF8 ("In attesa dell'audio"),
                              r.toNearestInt(), juce::Justification::centred, 2);
        }

        // Scala da -50 a +50 cent, con la zona accordata al centro
        for (int c = -50; c <= 50; c += 5)
        {
            const bool major = c % 25 == 0;
            const float h = major ? 12.0f : 7.0f;
            g.setColour (std::abs (c) <= 5 ? colours::play.withAlpha (0.8f) : colours::outline);
            g.fillRect (xForCents (scale, (float) c) - 0.5f, scale.getCentreY() - h / 2.0f, 1.0f, h);
        }

        if (note)
        {
            g.setColour (main);
            g.fillRoundedRectangle (juce::Rectangle<float> (3.0f, scale.getHeight()).withCentre ({ xForCents (scale, note->cents), scale.getCentreY() }), 1.5f);
        }

        // Le sei corde a vuoto: si accende quella che si sta accordando
        static constexpr int open[] = { 40, 45, 50, 55, 59, 64 };
        static const char* const labels[] = { "E2", "A2", "D3", "G3", "B3", "E4" };
        const float w = strings.getWidth() / 6.0f;
        g.setFont (fonts::mono (10.0f));

        for (int i = 0; i < 6; ++i)
        {
            auto cell = strings.removeFromLeft (w).reduced (1.5f, 0.0f);
            const bool lit = note && note->midi == open[i];
            g.setColour (lit ? main : colours::panelLight);
            g.fillRoundedRectangle (cell, 5.0f);
            g.setColour (lit ? colours::ink : colours::textDim);
            g.drawText (labels[i], cell, juce::Justification::centred);
        }
    }

private:
    static float xForCents (juce::Rectangle<float> r, float cents)
    {
        return juce::jmap (juce::jlimit (-50.0f, 50.0f, cents), -50.0f, 50.0f, r.getX() + 4.0f, r.getRight() - 4.0f);
    }

    devices::TunerDevice& device;
    Activity activity;
    std::optional<dsp::Note> note;
    double frequency = 0.0;
    int candidate = -1, repeats = 0, tick = 0;
    juce::uint32 lastHeard = 0;
    bool faded = false, wasRunning = false;
};

//==============================================================================
/** Noise gate: curva ingresso/uscita, soglia da trascinare e livello che si muove. */
class GateVisualiser final : public DeviceVisualiser
{
public:
    GateVisualiser (devices::NoiseGateDevice& d, juce::Colour c) : DeviceVisualiser (c), gate (d)
    {
        setRepaintsOnMouseActivity (true);
        setTooltip ("Trascina per la soglia: sotto questo livello il suono si spegne");
    }

    ~GateVisualiser() override      { endGesture(); }

    void refresh() override
    {
        const bool nowRunning = activity.update (gate.getBlockCount());
        const float peak = juce::Decibels::gainToDecibels (gate.inputPeak.take(), -100.0f);
        const float nextLevel = ! nowRunning ? -100.0f : juce::jmax (peak, level - 1.6f, -100.0f);
        const bool nowOpen = nowRunning && gate.open.load();
        const float nextGain = juce::Decibels::gainToDecibels (gate.currentGain.load(), -100.0f);
        const auto nextSettings = std::array { gate.threshold.getCurrentValue(), gate.reduction.getCurrentValue(), gate.hysteresis.getCurrentValue() };

        if (nowRunning != running || nowOpen != open || nextSettings != settings
             || ! juce::approximatelyEqual (nextLevel, level) || ! juce::approximatelyEqual (nextGain, gainDb))
        {
            running = nowRunning;
            open = nowOpen;
            level = nextLevel;
            gainDb = nextGain;
            settings = nextSettings;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        paintBackground (g);
        auto r = square();
        const float threshold = gate.threshold.getCurrentValue(), reduction = gate.reduction.getCurrentValue();

        g.setColour (colours::divider.brighter (0.15f));

        for (float db = -60.0f; db < 0.0f; db += 20.0f)
        {
            g.fillRect (xFor (r, db), r.getY(), 1.0f, r.getHeight());
            g.fillRect (r.getX(), yFor (r, db), r.getWidth(), 1.0f);
        }

        g.setColour (colours::outline);
        g.drawLine ({ r.getBottomLeft(), r.getTopRight() }, 1.0f);

        // Fascia dell'isteresi: qui il gate resta com'era
        const float closeAt = juce::jmax (minDb, threshold - gate.hysteresis.getCurrentValue());
        g.setColour (colour.withAlpha (0.1f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (r, closeAt), r.getY(), xFor (r, threshold), r.getBottom()));

        juce::Path curve;
        const float tx = xFor (r, threshold);
        curve.startNewSubPath (r.getX(), yFor (r, minDb + reduction));

        // Sotto la soglia il suono esce ridotto; il fondo del disegno e' -80 dB
        const float kneeIn = juce::jmin (threshold, minDb - reduction);

        if (kneeIn > minDb)
            curve.lineTo (xFor (r, kneeIn), r.getBottom());

        curve.lineTo (tx, yFor (r, threshold + reduction));
        curve.lineTo (tx, yFor (r, threshold));
        curve.lineTo (r.getRight(), r.getY());

        auto area = curve;
        area.lineTo (r.getBottomRight());
        area.lineTo (r.getBottomLeft());
        area.closeSubPath();
        g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.28f), 0.0f, r.getY(), colour.withAlpha (0.03f), 0.0f, r.getBottom(), false));
        g.fillPath (area);
        g.setColour (colour);
        g.strokePath (curve, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const juce::Point<float> handle (tx, yFor (r, threshold));
        const bool hot = dragged || (isMouseOver() && std::abs ((float) getMouseXYRelative().x - tx) < 12.0f);

        if (hot)
        {
            g.setColour (colour.withAlpha (0.25f));
            g.fillEllipse (juce::Rectangle<float> (24.0f, 24.0f).withCentre (handle));
        }

        g.setColour (hot ? colours::text : colour.brighter (0.4f));
        g.fillEllipse (juce::Rectangle<float> (hot ? 12.0f : 10.0f, hot ? 12.0f : 10.0f).withCentre (handle));

        // Il livello che entra adesso, sulla curva
        if (running && level > minDb)
        {
            const float out = juce::jmax (minDb, level + juce::jmax (reduction, gainDb));
            g.setColour (colours::text);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ xFor (r, juce::jmin (0.0f, level)), yFor (r, juce::jmin (0.0f, out)) }));
        }

        // Testo a destra del quadrato
        auto info = plotArea().withLeft (r.getRight() + 9.0f);
        auto state = info.removeFromTop (16.0f);
        g.setColour (! running ? colours::outline : open ? colours::play : colours::textDim);
        g.fillEllipse (state.removeFromLeft (8.0f).withSizeKeepingCentre (8.0f, 8.0f));
        g.setColour (running ? colours::text : colours::textDim);
        g.setFont (fonts::ui (10.0f, fonts::Weight::medium));
        g.drawText (! running ? "Fermo" : open ? "Aperto" : "Chiuso", state.withTrimmedLeft (4.0f), juce::Justification::centredLeft);

        auto row = [&] (const juce::String& name, const juce::String& value)
        {
            info.removeFromTop (8.0f);
            g.setFont (fonts::ui (9.5f, fonts::Weight::medium));
            g.setColour (colours::textDim);
            g.drawText (name, info.removeFromTop (12.0f), juce::Justification::centredLeft);
            g.setColour (colours::textMid);
            g.setFont (fonts::mono (10.5f));
            g.drawText (value, info.removeFromTop (14.0f), juce::Justification::centredLeft);
        };

        row ("Ingresso", running && level > -99.0f ? juce::String (juce::roundToInt (level)) + " dB" : "-");
        row ("Riduzione", running ? juce::String (juce::roundToInt (juce::jmin (0.0f, gainDb))) + " dB" : "-");
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;

        dragged = &gate.threshold;
        gate.edit.getUndoManager().beginNewTransaction ("Noise gate");
        before = dragged->getCurrentExplicitValue();
        dragged->parameterChangeGestureBegin();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged == nullptr)
            return;

        auto r = square();
        dragged->setParameter (juce::jlimit (minDb, 0.0f, juce::jmap (e.position.x, r.getX(), r.getRight(), minDb, 0.0f)),
                               juce::sendNotification);
        refresh();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        endGesture();
        repaint();
    }

private:
    static constexpr float minDb = -80.0f;

    void endGesture()
    {
        if (auto p = std::exchange (dragged, nullptr))
        {
            p->parameterChangeGestureEnd();
            parameters::recordChange (*p, before);
        }
    }

    juce::Rectangle<float> square() const
    {
        auto r = plotArea();
        return r.withWidth (juce::jmin (r.getHeight(), r.getWidth() - 66.0f));
    }

    static float xFor (juce::Rectangle<float> r, float db)
    {
        return juce::jmap (juce::jlimit (minDb, 0.0f, db), minDb, 0.0f, r.getX(), r.getRight());
    }

    static float yFor (juce::Rectangle<float> r, float db)
    {
        return juce::jmap (juce::jlimit (minDb, 0.0f, db), minDb, 0.0f, r.getBottom(), r.getY());
    }

    devices::NoiseGateDevice& gate;
    te::AutomatableParameter::Ptr dragged;
    float before = 0.0f;
    Activity activity;
    std::array<float, 3> settings {};
    float level = -100.0f, gainDb = 0.0f;
    bool open = false, running = false;
};

//==============================================================================
std::unique_ptr<DeviceVisualiser> createGuitarVisualiser (te::Plugin& p, juce::Colour c)
{
    if (auto gain = dynamic_cast<devices::GainDevice*> (&p))
        return std::make_unique<GainVisualiser> (*gain, c);

    if (auto tuner = dynamic_cast<devices::TunerDevice*> (&p))
        return std::make_unique<TunerVisualiser> (*tuner, c);

    if (auto gate = dynamic_cast<devices::NoiseGateDevice*> (&p))
        return std::make_unique<GateVisualiser> (*gate, c);

    return {};
}

} // namespace sonora
