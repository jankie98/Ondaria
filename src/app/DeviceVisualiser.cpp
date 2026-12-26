/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "DeviceVisualiser.h"
#include "../devices/AmpDevices.h"
#include "Dots.h"
#include "Surface.h"
#include "Theme.h"
#include "session/ParameterEdit.h"
#include "session/Sidechain.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    constexpr float minFreq = 20.0f, maxFreq = 20000.0f;

    float xForFreq (juce::Rectangle<float> r, float f)
    {
        return r.getX() + r.getWidth() * std::log (f / minFreq) / std::log (maxFreq / minFreq);
    }

    float freqForX (juce::Rectangle<float> r, float x)
    {
        const float p = juce::jlimit (0.0f, 1.0f, (x - r.getX()) / r.getWidth());
        return minFreq * std::pow (maxFreq / minFreq, p);
    }

    float yForDb (juce::Rectangle<float> r, float db, float minDb, float maxDb)
    {
        return juce::jmap (db, minDb, maxDb, r.getBottom(), r.getY());
    }

    float dbForY (juce::Rectangle<float> r, float y, float minDb, float maxDb)
    {
        return juce::jmap (y, r.getBottom(), r.getY(), minDb, maxDb);
    }

    /** Guadagno in dB di un filtro biquadratico a una frequenza. */
    float magnitudeDb (const juce::IIRCoefficients& c, double freq, double sampleRate)
    {
        const auto* k = c.coefficients;   // b0 b1 b2 a1 a2, gia' normalizzati
        const std::complex<double> z = std::polar (1.0, -juce::MathConstants<double>::twoPi * freq / sampleRate);
        const auto num = (double) k[0] + (double) k[1] * z + (double) k[2] * z * z;
        const auto den = 1.0 + (double) k[3] * z + (double) k[4] * z * z;
        return (float) juce::Decibels::gainToDecibels (std::abs (num) / std::abs (den), -120.0);
    }

    double sampleRateOf (te::Plugin& p)
    {
        const double sr = p.edit.engine.getDeviceManager().getSampleRate();
        return sr > 0.0 ? sr : 44100.0;
    }

    juce::String freqText (float f)
    {
        return f >= 1000.0f ? juce::String (f / 1000.0f, f >= 10000.0f ? 1 : 2) + " kHz"
                            : juce::String (juce::roundToInt (f)) + " Hz";
    }

    /** Righe di frequenza (100 Hz, 1 kHz, 10 kHz) e di livello. */
    void drawFreqGrid (juce::Graphics& g, juce::Rectangle<float> r, std::initializer_list<float> dbLines, float minDb, float maxDb, bool numbers)
    {
        g.setColour (display::grid());

        for (float f : { 100.0f, 1000.0f, 10000.0f })
            g.fillRect (xForFreq (r, f), r.getY(), 1.0f, r.getHeight());

        for (float db : dbLines)
        {
            g.fillRect (r.getX(), yForDb (r, db, minDb, maxDb), r.getWidth(), 1.0f);
        }

        if (! numbers)
            return;

        g.setColour (display::dim().withAlpha (0.6f));
        g.setFont (fonts::mono (10.5f));

        for (auto [f, label] : { std::pair { 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } })
            g.drawText (label, juce::Rectangle<float> (xForFreq (r, f) + 2.0f, r.getBottom() - 11.0f, 30.0f, 10.0f),
                        juce::Justification::centredLeft);
    }

    /** Curva a puntini, accesa piano fino al livello zeroY. */
    void drawCurve (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour tint, float zeroY,
                    const std::function<float (float x)>& yAtX)
    {
        surface::curve (g, r, tint,
                     [&] (float x) { return (r.getBottom() - yAtX (r.getX() + x * r.getWidth())) / r.getHeight(); },
                     (r.getBottom() - zeroY) / r.getHeight());
    }

    void drawHandle (juce::Graphics& g, juce::Point<float> p, juce::Colour colour, bool active, const juce::String& label)
    {
        const float radius = active ? 6.5f : 5.0f;

        if (active)
        {
            g.setColour (colour.withAlpha (0.25f));
            g.fillEllipse (juce::Rectangle<float> (radius * 4.0f, radius * 4.0f).withCentre (p));
        }

        const auto fill = active ? display::text() : colour.brighter (0.4f);
        g.setColour (fill);
        g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (p));

        if (label.isNotEmpty())
        {
            g.setColour (theme::textOn (fill));
            g.setFont (fonts::ui (11.0f, fonts::Weight::semibold));
            g.drawText (label, juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (p), juce::Justification::centred);
        }
    }

    /** Valore riassuntivo da mostrare in alto mentre si trascina o si passa sopra. */
    void drawReadout (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text)
    {
        if (text.isEmpty())
            return;

        g.setFont (fonts::mono (10.5f));
        const float w = juce::GlyphArrangement::getStringWidth (fonts::mono (10.5f), text) + 10.0f;
        auto box = juce::Rectangle<float> (r.getRight() - w, r.getY(), w, 15.0f);
        g.setColour (colours::display.withAlpha (0.9f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (display::text());
        g.drawText (text, box, juce::Justification::centred);
    }

    /** Somma rapida dei valori: se cambia, il disegno va rifatto. */
    template <typename... Values>
    double fingerprint (Values... v)
    {
        double h = 0.0, k = 1.0;
        ((h += (double) v * (k *= 1.618)), ...);
        return h;
    }

    /** Modifica di un parametro con trascinamento: una sola voce di annulla. */
    struct ParamGesture
    {
        std::vector<std::pair<te::AutomatableParameter::Ptr, float>> params;   // con il valore di partenza

        void begin (te::Plugin& plugin, const juce::String& name, std::initializer_list<te::AutomatableParameter*> ps)
        {
            end();
            plugin.edit.getUndoManager().beginNewTransaction (name);

            for (auto* p : ps)
            {
                p->parameterChangeGestureBegin();
                params.emplace_back (p, p->getCurrentExplicitValue());
            }
        }

        void end()
        {
            for (auto& [p, before] : params)
            {
                p->parameterChangeGestureEnd();
                parameters::recordChange (*p, before);
            }

            params.clear();
        }

        ~ParamGesture()     { end(); }
    };
}

void DeviceVisualiser::paintBackground (juce::Graphics& g) const
{
    surface::display (g, getLocalBounds().toFloat(), 8.0f);
}

//==============================================================================
/** EQ a 4 bande: curva di risposta reale e un punto per banda da trascinare. */
class EqualiserVisualiser final : public DeviceVisualiser
{
public:
    EqualiserVisualiser (te::EqualiserPlugin& p, juce::Colour c) : DeviceVisualiser (c), eq (p)
    {
        bands = { Band { p.loFreq, p.loGain, p.loQ, Band::lowShelf },
                  Band { p.midFreq1, p.midGain1, p.midQ1, Band::peak },
                  Band { p.midFreq2, p.midGain2, p.midQ2, Band::peak },
                  Band { p.hiFreq, p.hiGain, p.hiQ, Band::highShelf } };
        setRepaintsOnMouseActivity (true);
        setTooltip ("Trascina i punti per frequenza e guadagno, rotella per la larghezza, doppio clic per azzerare. "
                    "Le manopole accanto sono quelle della banda scelta");
    }

    void refresh() override
    {
        double h = 0.0;

        for (auto& b : bands)
            h += fingerprint (b.freq->getCurrentValue(), b.gain->getCurrentValue(), b.q->getCurrentValue());

        if (! juce::approximatelyEqual (h, lastFingerprint))
        {
            lastFingerprint = h;
            repaint();
        }
    }

    int getWantedWidth() const override     { return 344; }
    int getMaxControls() const override     { return 12; }

    bool showsControl (te::AutomatableParameter& p) const override
    {
        auto& b = bands[(size_t) selected];
        return &p == b.freq.get() || &p == b.gain.get() || &p == b.q.get();
    }

    juce::String controlName (te::AutomatableParameter& p) const override
    {
        for (auto& b : bands)
        {
            if (&p == b.freq.get())     return "Frequenza";
            if (&p == b.gain.get())     return "Guadagno";
            if (&p == b.q.get())        return "Larghezza";
        }

        return {};
    }

    void paint (juce::Graphics& g) override
    {
        surface::display (g, getLocalBounds().toFloat().withTrimmedBottom (chipsHeight()), 8.0f);
        const auto r = graphArea();
        drawFreqGrid (g, r, { -12.0f, 0.0f, 12.0f }, minDb, maxDb, ! compact);

        const double sr = sampleRateOf (eq);
        const float zeroY = yForDb (r, 0.0f, minDb, maxDb);
        std::array<juce::IIRCoefficients, 4> coeffs;

        // Ogni banda col suo colore, poi la somma: cio' che si sente davvero
        for (size_t i = 0; i < bands.size(); ++i)
        {
            coeffs[i] = bands[i].coefficients (sr);

            if (juce::approximatelyEqual (bands[i].gain->getCurrentValue(), 0.0f))
                continue;

            juce::Path fill;
            fill.startNewSubPath (r.getX(), zeroY);

            for (float x = r.getX(); x <= r.getRight(); x += 2.0f)
                fill.lineTo (x, juce::jlimit (r.getY(), r.getBottom(), yForDb (r, magnitudeDb (coeffs[i], freqForX (r, x), sr), minDb, maxDb)));

            fill.lineTo (r.getRight(), zeroY);
            fill.closeSubPath();
            g.setColour (bandColours[i].withAlpha ((int) i == selected ? 0.42f : 0.24f));
            g.fillPath (fill);
        }

        const auto dbAt = [&] (float f)
        {
            float db = 0.0f;

            for (size_t i = 0; i < bands.size(); ++i)
                if (! juce::approximatelyEqual (bands[i].gain->getCurrentValue(), 0.0f))
                    db += magnitudeDb (coeffs[i], f, sr);

            return db;
        };

        // Piena e sottile: qui si regola al decibel, i puntini sarebbero troppo grossi
        juce::Path total;

        for (float x = r.getX(); x <= r.getRight(); x += 1.0f)
        {
            const float y = juce::jlimit (r.getY(), r.getBottom(), yForDb (r, dbAt (freqForX (r, x)), minDb, maxDb));
            x > r.getX() ? total.lineTo (x, y) : total.startNewSubPath (x, y);
        }

        g.setColour (display::text());
        g.strokePath (total, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const int hot = dragging >= 0 ? dragging : (isMouseOver() ? handleAt (getMouseXYRelative().toFloat()) : -1);

        for (int i = 0; i < (int) bands.size(); ++i)
            drawHandle (g, handlePos (i), bandColours[i], i == hot, juce::String (i + 1));

        if (hot >= 0)
        {
            auto& b = bands[(size_t) hot];
            drawReadout (g, r, freqText (b.freq->getCurrentValue()) + "  " + gainText (b));
        }

        if (chipsHeight() > 0)
            for (int i = 0; i < (int) bands.size(); ++i)
                drawChip (g, i);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = handleAt (e.position);

        for (int i = 0; i < (int) bands.size(); ++i)
            if (i == dragging || (chipsHeight() > 0 && chipArea (i).contains (e.position)))
                select (i);

        if (dragging >= 0)
        {
            auto& b = bands[(size_t) dragging];
            gesture.begin (eq, "EQ", { b.freq.get(), b.gain.get() });
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging < 0)
            return;

        auto r = graphArea();
        auto& b = bands[(size_t) dragging];
        b.freq->setParameter (juce::jlimit (te::EqualiserPlugin::minFreq, te::EqualiserPlugin::maxFreq, freqForX (r, e.position.x)),
                              juce::sendNotification);
        b.gain->setParameter (juce::jlimit (te::EqualiserPlugin::minGain, te::EqualiserPlugin::maxGain, dbForY (r, e.position.y, minDb, maxDb)),
                              juce::sendNotification);
        refresh();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        gesture.end();
        dragging = -1;
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (auto i = handleAt (e.position); i >= 0)
        {
            eq.edit.getUndoManager().beginNewTransaction ("EQ");
            bands[(size_t) i].gain->setParameter (0.0f, juce::sendNotification);
            refresh();
        }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (auto i = handleAt (e.position); i >= 0)
        {
            auto& q = bands[(size_t) i].q;
            const float next = q->getCurrentValue() * (w.deltaY > 0 ? 1.15f : 1.0f / 1.15f);
            q->setParameter (juce::jlimit (te::EqualiserPlugin::minQ, te::EqualiserPlugin::maxQ, next), juce::sendNotification);
            refresh();
        }
        else
        {
            DeviceVisualiser::mouseWheelMove (e, w);
        }
    }

private:
    struct Band
    {
        enum Type { lowShelf, peak, highShelf };

        te::AutomatableParameter::Ptr freq, gain, q;
        Type type;

        juce::IIRCoefficients coefficients (double sr) const
        {
            const float f = juce::jlimit (minFreq, (float) sr * 0.49f, freq->getCurrentValue());
            const float g = juce::Decibels::decibelsToGain (gain->getCurrentValue());
            const float qv = q->getCurrentValue();

            switch (type)
            {
                case lowShelf:  return juce::IIRCoefficients::makeLowShelf (sr, f, qv, g);
                case highShelf: return juce::IIRCoefficients::makeHighShelf (sr, f, qv, g);
                case peak:      break;
            }

            return juce::IIRCoefficients::makePeakFilter (sr, f, qv, g);
        }
    };

    static constexpr float minDb = -21.0f, maxDb = 21.0f;
    const std::array<juce::Colour, 4> bandColours { getBandColour (0), getBandColour (1), getBandColour (2), getBandColour (3) };

    void select (int band)
    {
        if (std::exchange (selected, band) == band)
            return;

        repaint();

        if (onControlsChanged != nullptr)
            onControlsChanged();
    }

    static juce::String gainText (const Band& b)
    {
        const float gain = b.gain->getCurrentValue();
        return (gain > 0.05f ? "+" : "") + juce::String (gain, 1) + " dB";
    }

    /** Le quattro bande in fondo, se c'e' altezza: nome, guadagno e frequenza. */
    float chipsHeight() const                   { return getHeight() >= 110 ? 38.0f : 0.0f; }

    juce::Rectangle<float> graphArea() const
    {
        return getLocalBounds().toFloat().withTrimmedBottom (chipsHeight()).reduced (6.0f);
    }

    juce::Rectangle<float> chipArea (int i) const
    {
        const float w = ((float) getWidth() - 3.0f * 5.0f) / 4.0f;
        return { (float) i * (w + 5.0f), (float) getHeight() - 32.0f, w, 32.0f };
    }

    void drawChip (juce::Graphics& g, int i) const
    {
        static const char* const names[] { "Bassi", "Medi 1", "Medi 2", "Alti" };
        const auto area = chipArea (i);
        const auto& b = bands[(size_t) i];
        surface::raised (g, area, metrics::radius, isMouseOver() && area.contains (getMouseXYRelative().toFloat()), i == selected);

        if (i == selected)
            surface::ring (g, area, metrics::radius, bandColours[(size_t) i], 1.2f);

        auto text = area.reduced (7.0f, 3.0f);
        auto top = text.removeFromTop (13.0f);
        g.setColour (colours::text);
        g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
        g.drawText (names[i], top, juce::Justification::centredLeft, false);
        g.setFont (fonts::mono (10.5f));
        g.setColour (theme::readable (bandColours[(size_t) i]));
        const float f = b.freq->getCurrentValue();
        g.drawText (f >= 1000.0f ? juce::String (f / 1000.0f, 1) + "k" : juce::String (juce::roundToInt (f)), top, juce::Justification::centredRight, false);
        g.setColour (colours::textMid);
        g.drawText (gainText (b), text, juce::Justification::centredLeft, false);
    }

    juce::Point<float> handlePos (int i) const
    {
        auto r = graphArea();
        auto& b = bands[(size_t) i];
        return { xForFreq (r, b.freq->getCurrentValue()), yForDb (r, b.gain->getCurrentValue(), minDb, maxDb) };
    }

    int handleAt (juce::Point<float> p) const
    {
        int best = -1;
        float bestDist = 11.0f;

        for (int i = 0; i < (int) bands.size(); ++i)
            if (auto d = handlePos (i).getDistanceFrom (p); d < bestDist)
                std::tie (best, bestDist) = std::pair { i, d };

        return best;
    }

    te::EqualiserPlugin& eq;
    std::array<Band, 4> bands;
    int dragging = -1, selected = 0;
    double lastFingerprint = 0.0;
    ParamGesture gesture;
};

//==============================================================================
/** Filtro passa basso / passa alto: curva e frequenza di taglio da trascinare. */
class FilterVisualiser final : public DeviceVisualiser
{
public:
    FilterVisualiser (te::LowPassPlugin& p, juce::Colour c) : DeviceVisualiser (c), filter (p)
    {
        setRepaintsOnMouseActivity (true);
        setTooltip ("Trascina per la frequenza di taglio, doppio clic per passare da passa basso a passa alto");
    }

    void refresh() override
    {
        const double h = fingerprint (filter.frequency->getCurrentValue(), filter.isLowPass() ? 1.0f : 0.0f);

        if (! juce::approximatelyEqual (h, lastFingerprint))
        {
            lastFingerprint = h;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        paintBackground (g);
        auto r = plotArea();
        drawFreqGrid (g, r, { -24.0f, -12.0f, 0.0f }, minDb, maxDb, ! compact);

        const double sr = sampleRateOf (filter);
        const float cutoff = juce::jlimit (minFreq, (float) sr * 0.49f, filter.frequency->getCurrentValue());
        const auto c = filter.isLowPass() ? juce::IIRCoefficients::makeLowPass (sr, cutoff)
                                          : juce::IIRCoefficients::makeHighPass (sr, cutoff);

        drawCurve (g, r, tint, r.getBottom(),
                   [&] (float x) { return yForDb (r, magnitudeDb (c, freqForX (r, x), sr), minDb, maxDb); });

        const bool hot = dragging || (isMouseOver() && std::abs (getMouseXYRelative().x - handlePos().x) < 12.0f);
        drawHandle (g, handlePos(), tint, hot, {});

        g.setColour (display::dim());
        g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
        g.drawText (filter.isLowPass() ? "Passa basso" : "Passa alto", r.withHeight (14.0f), juce::Justification::topLeft);

        if (hot)
            drawReadout (g, r, freqText (cutoff));
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        dragging = true;
        gesture.begin (filter, "Filtro", { filter.frequency.get() });
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        filter.frequency->setParameter (juce::jlimit (10.0f, 22000.0f, freqForX (plotArea(), e.position.x)), juce::sendNotification);
        refresh();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        gesture.end();
        dragging = false;
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        filter.edit.getUndoManager().beginNewTransaction ("Filtro");
        filter.mode = filter.isLowPass() ? "highpass" : "lowpass";
        refresh();
    }

private:
    static constexpr float minDb = -36.0f, maxDb = 9.0f;

    juce::Point<float> handlePos() const
    {
        auto r = plotArea();
        return { xForFreq (r, filter.frequency->getCurrentValue()), yForDb (r, -3.0f, minDb, maxDb) };
    }

    te::LowPassPlugin& filter;
    bool dragging = false;
    double lastFingerprint = 0.0;
    ParamGesture gesture;
};

//==============================================================================
void addSidechainItems (juce::PopupMenu& m, te::Plugin& p)
{
    te::Plugin::Ptr plugin (&p);
    const auto current = sidechain::getSource (p);
    const auto sources = sidechain::getAvailableSources (p);

    const auto choose = [plugin] (te::EditItemID id)
    {
        plugin->edit.getUndoManager().beginNewTransaction ("Sidechain");
        sidechain::setSource (*plugin, dynamic_cast<te::AudioTrack*> (te::findTrackForID (plugin->edit, id)));
    };

    m.addItem ("Nessuno: ascolta questa traccia", true, current == nullptr, [choose] { choose ({}); });
    m.addSeparator();

    for (auto t : sources)
        m.addItem (t->getName(), true, t == current, [choose, id = t->itemID] { choose (id); });

    if (sources.empty())
        m.addItem ("Nessun'altra traccia da seguire", false, false, nullptr);
}

/** Compressore: curva ingresso/uscita con soglia da trascinare e rapporto con la rotella. Sotto,
    la traccia che lo comanda. */
class CompressorVisualiser final : public DeviceVisualiser
{
public:
    CompressorVisualiser (te::CompressorPlugin& p, juce::Colour c) : DeviceVisualiser (c), comp (p)
    {
        setRepaintsOnMouseActivity (true);
        source = sourceName();
    }

    /** Senza un'altra traccia da ascoltare la manopola Sidechain non farebbe niente. */
    bool showsControl (te::AutomatableParameter& p) const override
    {
        return &p != &comp.sidechainDb.getParameter() || source.isNotEmpty();
    }

    juce::String getTooltip() override
    {
        if (! isOverChip())
            return "Trascina per la soglia (dB), rotella per il rapporto";

        if (! sidechain::isSupported (comp))
            return "In un rack il compressore ascolta solo il suo suono: per seguire un'altra traccia mettilo fuori dal rack";

        return "Sidechain: scegli la traccia che decide quando comprimere, per esempio la cassa";
    }

    void refresh() override
    {
        if (auto now = sourceName(); now != source)
        {
            const bool wasOn = source.isNotEmpty();
            source = now;
            repaint();

            if (wasOn != source.isNotEmpty() && onControlsChanged != nullptr)
                onControlsChanged();
        }

        const double h = fingerprint (comp.thresholdGain.getCurrentValue(), comp.ratio.getCurrentValue(), comp.outputDb.getCurrentValue());

        if (! juce::approximatelyEqual (h, lastFingerprint))
        {
            lastFingerprint = h;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        surface::display (g, screen(), 8.0f);
        paintChip (g);
        auto r = square();

        // Griglia ogni 12 dB e diagonale 1:1
        g.setColour (display::grid());

        for (float db = -48.0f; db < 0.0f; db += 12.0f)
        {
            g.fillRect (xForIn (r, db), r.getY(), 1.0f, r.getHeight());
            g.fillRect (r.getX(), yForOut (r, db), r.getWidth(), 1.0f);
        }

        g.setColour (display::grid());
        g.drawLine ({ r.getBottomLeft(), r.getTopRight() }, 1.0f);

        // Curva di trasferimento
        const float makeup = comp.outputDb.getCurrentValue();
        surface::curve (g, r, tint, [&] (float x)
        {
            return 1.0f - (outputFor (minDb * (1.0f - x)) + makeup) / minDb;
        });

        const bool hot = dragging || (isMouseOver() && handlePos().getDistanceFrom (getMouseXYRelative().toFloat()) < 14.0f);
        drawHandle (g, handlePos(), tint, hot, {});

        if (compact)
            return;

        // Testo a destra del quadrato
        auto info = screen().reduced (6.0f).withLeft (r.getRight() + 8.0f);
        // Nel pannello basso le etichette non ci stanno: i valori si capiscono dall'unita' di misura
        const bool labels = info.getHeight() >= 76.0f;
        const float rowHeight = labels ? 24.0f : info.getHeight() / 2.0f;

        const auto label = [&] (const char* name)
        {
            if (! labels)
                return;

            g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
            g.setColour (display::dim());
            g.drawText (name, info.removeFromTop (13.0f), juce::Justification::centredLeft);
        };

        label ("Soglia");
        dots::text (g, juce::String (juce::roundToInt (thresholdDb())) + " dB", info.removeFromTop (rowHeight), 2.0f, colours::displayWarm, juce::Justification::centredLeft, juce::Colour());

        if (labels)
            info.removeFromTop (6.0f);

        label ("Rapporto");
        const float rat = comp.ratio.getCurrentValue();
        const float ratio = rat > 0.001f ? 1.0f / rat : 0.0f;
        const bool whole = std::abs (ratio - std::round (ratio)) < 0.05f || ratio >= 10.0f;
        dots::text (g, (ratio <= 0.0f || ratio > 99.0f ? juce::String ("inf") : (whole ? juce::String (juce::roundToInt (ratio)) : juce::String (ratio, 1))) + " : 1", info.removeFromTop (rowHeight), 2.0f, colours::displayWarm, juce::Justification::centredLeft, juce::Colour());
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (chipHeight() > 0.0f && chip().contains (e.position))
        {
            if (sidechain::isSupported (comp))
            {
                juce::PopupMenu m;
                addSidechainItems (m, comp);
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (chip().toNearestInt())));
            }

            return;
        }

        dragging = true;
        gesture.begin (comp, "Compressore", { &comp.thresholdGain.getParameter() });
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging)
            return;

        auto r = square();
        const float db = juce::jlimit (-40.0f, 0.0f, juce::jmap (e.position.x, r.getX(), r.getRight(), minDb, 0.0f));
        comp.thresholdGain.setParameter (juce::Decibels::decibelsToGain (db), juce::sendNotification);
        refresh();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        gesture.end();
        dragging = false;
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        // Il parametro e' 1/rapporto: rotella in su = compressione piu' forte
        comp.edit.getUndoManager().beginNewTransaction ("Compressore");
        const float current = juce::jmax (0.05f, comp.ratio.getCurrentValue());
        comp.ratio.setParameter (juce::jlimit (0.05f, 0.95f, current * (w.deltaY > 0 ? 1.0f / 1.2f : 1.2f)), juce::sendNotification);
        refresh();
    }

private:
    static constexpr float minDb = -60.0f;

    float chipHeight() const                    { return ! compact && getHeight() >= 80 ? 30.0f : 0.0f; }
    juce::Rectangle<float> chip() const         { return getLocalBounds().toFloat().removeFromBottom (24.0f); }
    juce::Rectangle<float> screen() const       { return getLocalBounds().toFloat().withTrimmedBottom (chipHeight()); }
    bool isOverChip() const                     { return chipHeight() > 0.0f && isMouseOver() && chip().contains (getMouseXYRelative().toFloat()); }

    /** Vuoto se il compressore ascolta la sua traccia. */
    juce::String sourceName() const
    {
        const auto t = sidechain::getSource (comp);
        return t != nullptr ? t->getName() : juce::String();
    }

    void paintChip (juce::Graphics& g) const
    {
        if (chipHeight() <= 0.0f)
            return;

        const bool on = source.isNotEmpty(), available = sidechain::isSupported (comp);
        auto r = chip();
        surface::raised (g, r, metrics::radius, available && isOverChip(), on);

        if (on)
            surface::ring (g, r, metrics::radius, tint, 1.2f);

        r = r.reduced (10.0f, 0.0f);
        g.setFont (fonts::ui (11.5f, fonts::Weight::medium));

        if (available)
        {
            const auto arrow = r.removeFromRight (8.0f).withSizeKeepingCentre (8.0f, 5.0f);
            juce::Path p;
            p.startNewSubPath (arrow.getTopLeft());
            p.lineTo (arrow.getCentreX(), arrow.getBottom());
            p.lineTo (arrow.getTopRight());
            g.setColour (colours::textDim);
            g.strokePath (p, juce::PathStrokeType (1.4f));
            r.removeFromRight (6.0f);
        }

        g.setColour (on ? colours::text : available ? colours::textMid : colours::textDim);
        g.drawText (on ? "Sidechain: " + source : available ? juce::String ("Sidechain: nessuno") : juce::String ("Sidechain: non in un rack"),
                    r, juce::Justification::centredLeft, true);
    }

    juce::Rectangle<float> square() const
    {
        auto r = screen().reduced (6.0f);
        return compact ? r : r.withWidth (juce::jmin (r.getHeight(), r.getWidth() - 70.0f));
    }

    static float xForIn (juce::Rectangle<float> r, float db)    { return juce::jmap (db, minDb, 0.0f, r.getX(), r.getRight()); }
    static float yForOut (juce::Rectangle<float> r, float db)   { return juce::jmap (db, minDb, 0.0f, r.getBottom(), r.getY()); }

    float thresholdDb() const   { return juce::Decibels::gainToDecibels (comp.thresholdGain.getCurrentValue()); }

    float outputFor (float in) const
    {
        const float t = thresholdDb();
        return in <= t ? in : t + (in - t) * comp.ratio.getCurrentValue();
    }

    juce::Point<float> handlePos() const
    {
        auto r = square();
        const float t = thresholdDb();
        return { xForIn (r, t), juce::jlimit (r.getY(), r.getBottom(), yForOut (r, t + comp.outputDb.getCurrentValue())) };
    }

    te::CompressorPlugin& comp;
    juce::String source;
    bool dragging = false;
    double lastFingerprint = 0.0;
    ParamGesture gesture;
};

//==============================================================================
/** Un valore solo sul suo piccolo display, per gli effetti che non hanno una curva da mostrare. */
class ReadoutVisualiser final : public DeviceVisualiser
{
public:
    ReadoutVisualiser (juce::Colour c, std::function<juce::String()> textIn) : DeviceVisualiser (c), text (std::move (textIn))
    {
        setInterceptsMouseClicks (false, false);
    }

    int getWantedWidth() const override     { return 132; }

    void refresh() override
    {
        if (auto now = text(); std::exchange (shown, now) != now)
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto all = getLocalBounds().toFloat();
        const auto box = all.withSizeKeepingCentre (juce::jmin (all.getWidth(), 190.0f), juce::jmin (all.getHeight(), all.getWidth() > 160.0f ? 48.0f : 38.0f));
        const float pitch = dots::textWidth (shown, 3.0f) <= box.getWidth() - 20.0f ? 3.0f : 2.0f;
        surface::display (g, box, 6.0f);
        dots::text (g, dots::fit (shown, pitch, box.getWidth() - 12.0f), box, pitch, colours::displayWarm, juce::Justification::centred, juce::Colour());
    }

private:
    std::function<juce::String()> text;
    juce::String shown;
};

//==============================================================================
/** Il synth: l'inviluppo e tre pagine di manopole (volume, voce, filtro). Tutte insieme sarebbero
    una sessantina, e mostrare le prime otto lasciava fuori proprio attacco e rilascio.
*/
class SynthVisualiser final : public DeviceVisualiser
{
public:
    SynthVisualiser (te::FourOscPlugin& p, juce::Colour c) : DeviceVisualiser (c), synth (p)
    {
        auto& osc = *p.oscParams[0];
        params = { { { p.ampAttack, p.ampDecay, p.ampSustain, p.ampRelease, p.ampVelocity, p.legato, p.masterLevel },
                     { osc.tune, osc.fineTune, osc.level, osc.pulseWidth, osc.detune, osc.spread, osc.pan },
                     { p.filterAttack, p.filterDecay, p.filterSustain, p.filterRelease, p.filterFreq, p.filterResonance, p.filterAmount, p.filterKey } } };
        setRepaintsOnMouseActivity (true);
        hasFilter = p.filterTypeValue.get() != 0;
    }

    int getMaxControls() const override                                 { return 22; }
    bool offersControl (te::AutomatableParameter& p) const override     { return pageOf (p) >= 0; }
    bool showsControl (te::AutomatableParameter& p) const override      { return pageOf (p) == page; }

    juce::String controlName (te::AutomatableParameter& p) const override
    {
        // Dentro la pagina del filtro il prefisso "Filtro" e' di troppo
        static const char* const filterNames[] { "Attacco", "Decadim.", "Sostegno", "Rilascio", "Frequenza", "Risonanza", "Quanto", "Segue nota" };

        for (size_t i = 0; i < params[filter].size(); ++i)
            if (params[filter][i].get() == &p)
                return filterNames[i];

        return &p == synth.ampDecay.get() ? "Decadim." : "";
    }

    void refresh() override
    {
        const auto env = envelope();
        const double h = fingerprint (env[0]->getCurrentValue(), env[1]->getCurrentValue(), env[2]->getCurrentValue(), env[3]->getCurrentValue());

        // Un preset puo' accendere o spegnere il filtro
        if (std::exchange (hasFilter, synth.filterTypeValue.get() != 0) != hasFilter)
        {
            if (! hasFilter && page == filter)
                select (volume);

            repaint();
        }

        if (! juce::approximatelyEqual (h, lastFingerprint))
        {
            lastFingerprint = h;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto screen = getLocalBounds().toFloat().withTrimmedBottom (chipsHeight());
        surface::display (g, screen, 8.0f);
        auto r = screen.reduced (8.0f, 10.0f);

        // Tempi su scala compressa, cosi' anche quelli lunghi stanno nel riquadro
        const auto env = envelope();
        auto squash = [] (float seconds) { return std::sqrt (juce::jmax (0.0f, seconds)); };
        const float a = squash (env[0]->getCurrentValue());
        const float d = squash (env[1]->getCurrentValue());
        const float rel = squash (env[3]->getCurrentValue());
        const float hold = 0.6f;
        const float total = juce::jmax (0.001f, a + d + hold + rel);
        const float sustain = juce::jlimit (0.0f, 1.0f, env[2]->getCurrentValue() / 100.0f);

        surface::curve (g, r, tint, [&] (float x)
        {
            // Decadimento e rilascio rapidi all'inizio, poi piu' lenti
            const float t = x * total;

            if (t < a)                  return t / a;
            if (t < a + d)              return sustain + (1.0f - sustain) * std::pow (1.0f - (t - a) / d, 2.0f);
            if (t < a + d + hold)       return sustain;
            return sustain * std::pow (juce::jmax (0.0f, 1.0f - (t - a - d - hold) / juce::jmax (0.001f, rel)), 2.0f);
        });

        g.setColour (display::dim());
        g.setFont (fonts::ui (11.0f));
        g.drawText (page == filter ? "Inviluppo del filtro" : "Inviluppo del volume", screen.reduced (8.0f, 5.0f).removeFromTop (12.0f), juce::Justification::topRight);

        if (chipsHeight() > 0)
            for (int i = 0; i < numPages(); ++i)
            {
                static const char* const names[] { "Volume", "Voce", "Filtro" };
                const auto area = chipArea (i);
                surface::raised (g, area, metrics::radius, isMouseOver() && area.contains (getMouseXYRelative().toFloat()), i == page);

                if (i == page)
                    surface::ring (g, area, metrics::radius, tint, 1.2f);

                g.setColour (i == page ? colours::text : colours::textMid);
                g.setFont (fonts::ui (11.5f, fonts::Weight::medium));
                g.drawText (names[i], area, juce::Justification::centred, false);
            }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < numPages() && chipsHeight() > 0; ++i)
            if (chipArea (i).contains (e.position))
                select (i);
    }

private:
    enum { volume, voice, filter };

    int numPages() const            { return hasFilter ? 3 : 2; }
    float chipsHeight() const       { return getHeight() >= 100 ? 30.0f : 0.0f; }

    juce::Rectangle<float> chipArea (int i) const
    {
        const float n = (float) numPages(), w = ((float) getWidth() - (n - 1.0f) * 5.0f) / n;
        return { (float) i * (w + 5.0f), (float) getHeight() - 24.0f, w, 24.0f };
    }

    int pageOf (te::AutomatableParameter& p) const
    {
        for (int i = 0; i < (int) params.size(); ++i)
            for (auto& q : params[(size_t) i])
                if (q.get() == &p)
                    return i;

        return -1;
    }

    const std::vector<te::AutomatableParameter::Ptr>& envelope() const     { return params[page == filter ? filter : volume]; }

    void select (int newPage)
    {
        if (std::exchange (page, newPage) == newPage)
            return;

        repaint();

        if (onControlsChanged != nullptr)
            onControlsChanged();
    }

    te::FourOscPlugin& synth;
    std::array<std::vector<te::AutomatableParameter::Ptr>, 3> params;
    int page = volume;
    bool hasFilter = false;
    double lastFingerprint = 0.0;
};

//==============================================================================
juce::Colour getBandColour (int band)
{
    static constexpr juce::uint32 all[] { 0xffffd21f, 0xff22c3f3, 0xffff7f93, 0xffa284f7 };
    return juce::Colour (all[juce::jlimit (0, 3, band)]);
}

std::unique_ptr<DeviceVisualiser> DeviceVisualiser::create (te::Plugin& p, juce::Colour c)
{
    if (auto eq = dynamic_cast<te::EqualiserPlugin*> (&p))
        return std::make_unique<EqualiserVisualiser> (*eq, c);

    if (auto f = dynamic_cast<te::LowPassPlugin*> (&p))
        return std::make_unique<FilterVisualiser> (*f, c);

    if (auto comp = dynamic_cast<te::CompressorPlugin*> (&p))
        return std::make_unique<CompressorVisualiser> (*comp, c);

    // Quello che si legge al volo: il tempo delle ripetizioni, la stanza, la velocita'.
    // La scheda tiene in vita il device finche' esiste il disegno
    const auto hertz = [] (float hz) { return juce::String (hz, 2) + " Hz"; };

    if (auto d = dynamic_cast<te::DelayPlugin*> (&p))
        return std::make_unique<ReadoutVisualiser> (c, [d] { return juce::String (d->lengthMs.get()) + " ms"; });

    if (auto echo = dynamic_cast<devices::EchoDevice*> (&p))
        return std::make_unique<ReadoutVisualiser> (c, [echo] { return echo->time.getCurrentValueAsStringWithLabel(); });

    if (auto rv = dynamic_cast<te::ReverbPlugin*> (&p))
        return std::make_unique<ReadoutVisualiser> (c, [rv] { return "Stanza " + rv->roomSizeParam->getCurrentValueAsString(); });

    if (auto ch = dynamic_cast<te::ChorusPlugin*> (&p))
        return std::make_unique<ReadoutVisualiser> (c, [ch, hertz] { return hertz (ch->speedHz.get()); });

    if (auto ch = dynamic_cast<devices::ChorusDevice*> (&p))
        return std::make_unique<ReadoutVisualiser> (c, [ch, hertz] { return hertz (ch->rate.getCurrentValue()); });

    if (auto ph = dynamic_cast<te::PhaserPlugin*> (&p))
        return std::make_unique<ReadoutVisualiser> (c, [ph, hertz] { return hertz (ph->rate.get()); });

    if (auto synth = dynamic_cast<te::FourOscPlugin*> (&p))
        return std::make_unique<SynthVisualiser> (*synth, c);

    if (auto sampler = createSamplerVisualiser (p, c))
        return sampler;

    if (auto amp = createAmpVisualiser (p, c))
        return amp;

    return createGuitarVisualiser (p, c);
}

} // namespace sonora
