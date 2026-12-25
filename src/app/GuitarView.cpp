/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarView.h"
#include "DeviceVisualiser.h"
#include "FreezeUI.h"
#include "GuitarGear.h"
#include "ParameterControl.h"
#include "RecordingUI.h"
#include "devices/AmpDevices.h"
#include "session/ParameterEdit.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    constexpr float cardRadius = 12.0f;
    constexpr int gap = 10, inputWidth = 116, outputWidth = 154, boardHeight = 236, recordHeight = 138, headerHeight = 40;

    void drawCard (juce::Graphics& g, juce::Rectangle<int> r)
    {
        surface::panel (g, r.toFloat(), cardRadius);
    }

    float textWidth (const juce::Font& f, const juce::String& s)
    {
        return juce::GlyphArrangement::getStringWidth (f, s);
    }

    /** Pulsante che apre un elenco: testo a sinistra, freccia a destra. */
    class MenuButton final : public juce::Button
    {
    public:
        MenuButton() : juce::Button ({}) {}

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds();
            surface::raised (g, r.toFloat(), metrics::radius, over, down);
            r.reduce (9, 0);
            icons::draw (g, icons::chevron (0), r.removeFromRight (10).withSizeKeepingCentre (10, 10).toFloat(), colours::textMid);
            g.setColour (colours::text);
            g.setFont (fonts::ui (12.0f, fonts::Weight::medium));
            g.drawText (getButtonText(), r.withTrimmedRight (5), juce::Justification::centredLeft, true);
        }
    };

    /** I segni accanto a un meter, con la stessa scala (da -60 a +6 dB). */
    void drawMeterScale (juce::Graphics& g, juce::Rectangle<int> meter, int x)
    {
        g.setFont (fonts::mono (10.5f));
        g.setColour (colours::textMid);

        for (int db : { 0, -12, -24, -48 })
        {
            const float y = (float) meter.getBottom() - (float) meter.getHeight() * ((float) db + 60.0f) / 66.0f;
            g.drawText (juce::String (db), juce::Rectangle<float> ((float) x, y - 6.0f, 26.0f, 12.0f), juce::Justification::centredLeft);
        }
    }

    void drawColumnTitle (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r)
    {
        g.setColour (colours::text);
        g.setFont (fonts::ui (13.0f, fonts::Weight::semibold));
        g.drawText (s, r, juce::Justification::centred);
    }

    te::Plugin::Array modulesOf (te::AudioTrack* t)
    {
        return t != nullptr ? guitar::getModules (*t) : te::Plugin::Array();
    }

    /** Ampli e casse stanno sopra, in grande: nella catena hanno solo il loro posto. */
    bool isRigPart (te::Plugin& p)
    {
        return guitar::isAmp (p) || dynamic_cast<devices::CabinetDevice*> (&p) != nullptr;
    }

    void changeParameter (te::AutomatableParameter& p, float value, const juce::String& what)
    {
        p.getEdit().getUndoManager().beginNewTransaction (what);
        const float before = p.getCurrentExplicitValue();
        p.setParameter (value, juce::sendNotification);
        parameters::recordChange (p, before);
    }
}

//==============================================================================
/** Da dove entra la chitarra e quanto forte. */
class GuitarView::InputColumn final : public juce::Component
{
public:
    explicit InputColumn (GuitarView& v) : view (v)
    {
        chooser.setTooltip (juce::String::fromUTF8 ("L'ingresso della scheda dove \xc3\xa8 collegata la chitarra"));
        chooser.onClick = [this] { showInputs(); };

        trim.setTooltip (juce::String::fromUTF8 ("Trim: regola il livello prima di tutto, anche della registrazione DI. "
                                                 "Vale per questo ingresso della scheda. Doppio clic per 0 dB"));
        trim.getProperties().set (bipolarKnob, true);
        trim.onValueChange = [this]
        {
            if (auto d = device())
                d->setInputGainDb (juce::exactlyEqual (trim.getValue(), 0.5) ? 0.0f : (float) juce::jmap (trim.getValue(), -range, range));

            repaint();
        };
        trim.onReset = [this] { trim.setValue (0.5, juce::sendNotificationSync); };

        configure.setOnColours (colours::accent, colours::ink);
        configure.setToggleState (true, juce::dontSendNotification);
        configure.setTooltip ("Apre le impostazioni audio per scegliere la scheda e i suoi ingressi");
        configure.onClick = [this] { if (view.onShowAudioSettings) view.onShowAudioSettings(); };

        for (auto c : std::initializer_list<juce::Component*> { &chooser, &meter, &trim })
            addAndMakeVisible (c);

        addChildComponent (configure);
    }

    ~InputColumn() override     { connect (nullptr); }

    void refresh()
    {
        auto d = device();

        if (d != connected)
            connect (d);

        chooser.setButtonText (view.track == nullptr ? juce::String() : d != nullptr ? recording::getInputName (*view.track) : recording::getInput (*view.track).isEmpty() ? juce::String ("Scegli...") : juce::String ("Assente"));
        trim.setVisible (d != nullptr);
        configure.setVisible (d == nullptr);

        if (d != nullptr)
        {
            if (! trim.isMouseButtonDown())
                trim.setValue (juce::jmap ((double) d->getInputGainDb(), -range, range, 0.0, 1.0), juce::dontSendNotification);

            meter.setMono (d->getChannels().size() == 1);
        }

        // Il consiglio guarda il piu' alto degli ultimi due secondi
        const auto now = juce::Time::getMillisecondCounter();

        if (const float level = meter.getLevelDb(); level >= highest || now - highestTime > 2000)
        {
            highest = level;
            highestTime = now;
        }

        const auto next = d == nullptr ? Advice::noInput : highest < guitarlevel::silent ? Advice::silent : highest < guitarlevel::low ? Advice::low
                                       : highest > guitarlevel::clipping ? Advice::clipping : highest > guitarlevel::high ? Advice::high : Advice::good;

        if (next != advice || ! juce::approximatelyEqual (shownTrim, trim.getValue()))
        {
            advice = next;
            shownTrim = trim.getValue();
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        drawCard (g, getLocalBounds());
        drawColumnTitle (g, "Ingresso", titleArea);
        drawMeterScale (g, meter.getBounds(), meter.getRight() + 8);

        const auto [text, colour] = [this]() -> std::pair<juce::String, juce::Colour>
        {
            switch (advice)
            {
                case Advice::noInput:   return { "Nessun ingresso", colours::textMid };
                case Advice::silent:    return { "Suona qualcosa", colours::textDim };
                case Advice::low:       return { "Alza il trim", colours::warning };
                case Advice::good:      return { "Livello giusto", colours::play };
                case Advice::high:      return { "Un po' alto", colours::warning };
                case Advice::clipping:  return { "Troppo alto", colours::record };
            }

            return {};
        }();

        g.setColour (theme::readable (colour));
        g.setFont (fonts::ui (11.0f));
        g.drawText (text, adviceArea, juce::Justification::centred);

        // Senza ingresso, al posto del trim c'e' il pulsante per averne uno
        if (advice == Advice::noInput)
            return;

        auto label = labelArea;
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (13.0f));
        g.drawText ("Trim", label.removeFromTop (17), juce::Justification::centred);
        g.setFont (fonts::mono (11.5f));
        g.setColour (colours::text);
        const double db = juce::jmap (trim.getValue(), -range, range);
        g.drawText ((db > 0.04 ? "+" : "") + juce::String (std::abs (db) < 0.05 ? 0.0 : db, 1) + " dB", label.removeFromTop (15), juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 12);
        titleArea = r.removeFromTop (18);
        r.removeFromTop (8);
        chooser.setBounds (r.removeFromTop (30));
        r.removeFromTop (8);
        labelArea = r.removeFromBottom (32);
        const int knob = juce::jlimit (36, 52, r.getHeight() / 3);
        trim.setBounds (r.removeFromBottom (knob).withSizeKeepingCentre (knob, knob));
        configure.setBounds (trim.getBounds().getUnion (labelArea).withSizeKeepingCentre (labelArea.getWidth(), 34));
        adviceArea = r.removeFromBottom (20).expanded (8, 0);
        r.removeFromBottom (2);
        meter.setBounds (r.withSizeKeepingCentre (14, juce::jmin (r.getHeight(), 260)).translated (-15, 0));
    }

private:
    enum class Advice { noInput, silent, low, good, high, clipping };
    static constexpr double range = 24.0;

    te::WaveInputDevice* device() const
    {
        return view.track != nullptr ? guitar::getInputDevice (*view.track) : nullptr;
    }

    void connect (te::WaveInputDevice* d)
    {
        // Cambiando scheda il motore distrugge gli ingressi: a quello di prima non si parla piu'
        const auto alive = view.engine.getDeviceManager().getWaveInputDevices();

        if (connected != nullptr && std::find (alive.begin(), alive.end(), connected) == alive.end())
            meter.forgetMeasurer();

        connected = d;
        meter.setMeasurer (d != nullptr ? &d->levelMeasurer : nullptr);
    }

    void showInputs()
    {
        if (view.track == nullptr)
            return;

        juce::PopupMenu m;
        const auto current = connected != nullptr ? recording::getAudioInputID (*connected) : juce::String();

        for (auto& c : recording::getInputChoices (view.track->edit))
            if (recording::isAudioInputID (c.id))
                m.addItem (recordingui::nameWithNumber (c), true, c.id == current, [this, c]
                {
                    if (view.track == nullptr)
                        return;

                    recording::setInput (*view.track, c.id);

                    if (view.recorder != nullptr)
                        view.recorder->syncInputs();
                });

        if (m.getNumItems() == 0)
            m.addItem ("Nessun ingresso audio attivo", false, false, nullptr);

        m.addSeparator();
        m.addItem ("Configura la chitarra...", [this] { view.showSetup (true); });
        m.addItem ("Impostazioni audio...", [this] { if (view.onShowAudioSettings) view.onShowAudioSettings(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (chooser));
    }

    GuitarView& view;
    MenuButton chooser;
    LevelMeter meter;
    KnobSlider trim;
    FlatButton configure { "Configura audio", 11.5f };
    te::WaveInputDevice* connected = nullptr;
    juce::Rectangle<int> titleArea, adviceArea, labelArea;
    Advice advice = Advice::noInput;
    float highest = -100.0f;
    juce::uint32 highestTime = 0;
    double shownTrim = 0.0;
};

//==============================================================================
/** Livello, ascolto e volume di quello che esce. */
class GuitarView::OutputColumn final : public juce::Component
{
public:
    explicit OutputColumn (GuitarView& v) : view (v)
    {
        listen.setTooltip (juce::String::fromUTF8 ("Senti la chitarra attraverso la catena. Con le casse accese un microfono o una chitarra "
                                                   "vicina possono fischiare: usa le cuffie o parti a volume basso. Se con Ascolto acceso senti "
                                                   "anche il suono pulito, abbassa l'ascolto diretto sulla scheda (sulla UMC404HD gira MIX verso PB)"));
        listen.onClick = [this]
        {
            if (view.track != nullptr && view.recorder != nullptr)
            {
                guitar::setListening (*view.recorder, *view.track, ! guitar::isListening (*view.track));

                if (guitar::isListening (*view.track))
                    view.confirmListening ("Ascolto acceso. Se senti anche il suono pulito, abbassa l'ascolto diretto sulla scheda");
            }

            refresh();
        };

        addAndMakeVisible (listen);
        addAndMakeVisible (meter);
    }

    void setTrack (te::AudioTrack* t)
    {
        volume.reset();
        auto level = t != nullptr ? t->getLevelMeterPlugin() : nullptr;
        meter.setMeasurer (level != nullptr ? &level->measurer : nullptr);

        if (auto fader = t != nullptr ? t->getVolumePlugin() : nullptr)
        {
            volume = std::make_unique<ParameterControl> (fader->volParam, te::RackType::Ptr());
            volume->setLarge (true);
            volume->setColour (t->getColour());
            addAndMakeVisible (*volume);
        }

        resized();
    }

    void refresh()
    {
        const bool on = view.track != nullptr && view.recorder != nullptr && view.recorder->isArmed (*view.track);
        const bool input = view.track != nullptr && guitar::getInputDevice (*view.track) != nullptr;
        listen.setToggleState (on && input, juce::dontSendNotification);
        listen.setEnabled (input);

        if (const bool warn = view.track != nullptr && ! on && input; warn != warning || input != hasInput)
        {
            warning = warn;
            hasInput = input;
            resized();
            repaint();
        }

        if (volume != nullptr)
            volume->refresh();

        meter.refresh();
    }

    void setLatency (const juce::String& s)
    {
        latency = s;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        drawCard (g, getLocalBounds());
        drawColumnTitle (g, "Uscita", titleArea);
        g.setFont (fonts::ui (11.0f));
        g.setColour (warning ? theme::readable (colours::warning) : colours::textMid);
        g.drawFittedText (! hasInput ? juce::String ("Serve un ingresso audio")
                          : warning  ? juce::String::fromUTF8 ("L'ampli non si sente: Ascolto \xc3\xa8 spento") : "Ritardo stimato " + latency,
                          noteArea, juce::Justification::centredTop, 2, 1.0f);
    }

    void resized() override
    {
        const bool low = getHeight() < 270;
        auto r = getLocalBounds().reduced (10, low ? 8 : 12);
        const int space = low ? 5 : 8;
        titleArea = r.removeFromTop (18);
        r.removeFromTop (space);
        meter.setBounds (r.removeFromTop (low ? 56 : 84));
        r.removeFromTop (space);
        listen.setBounds (r.removeFromTop (low ? 28 : 32));
        r.removeFromTop (space - 1);
        noteArea = r.removeFromTop (low && ! warning ? 14 : 28).expanded (6, 0);

        if (volume != nullptr)
            volume->setBounds (r.removeFromBottom (juce::jmin (94, r.getHeight())));
    }

private:
    class ListenButton final : public juce::Button
    {
    public:
        ListenButton() : juce::Button ("Ascolto") {}

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const bool on = getToggleState();
            const auto r = getLocalBounds();
            const auto fill = on ? colours::warning : juce::Colour();

            if (isEnabled())
            {
                surface::raised (g, r.toFloat(), metrics::radius + 1.0f, over, down, fill);
            }
            else
            {
                g.setColour (colours::outline);
                g.drawRoundedRectangle (r.toFloat().reduced (1.0f), metrics::radius, 1.0f);
            }

            const auto ink = ! isEnabled() ? colours::textDim : on ? theme::textOn (colours::warning) : colours::text;
            const auto font = fonts::ui (12.0f, fonts::Weight::semibold);
            const juce::String label = on ? "Ascolto attivo" : isEnabled() ? "Accendi Ascolto" : "Ascolto";
            auto c = r.withSizeKeepingCentre ((int) textWidth (font, label) + 23, r.getHeight());
            icons::draw (g, icons::headphones(), c.removeFromLeft (14).withSizeKeepingCentre (14, 14).toFloat(), ink);
            g.setColour (ink);
            g.setFont (font);
            g.drawText (label, c.withTrimmedLeft (7), juce::Justification::centredLeft, false);
        }
    };

    /** Livello ad arco, da -40 a +3 dB, con il picco degli ultimi secondi in cifre. */
    class Arc final : public juce::Component
    {
    public:
        ~Arc() override         { setMeasurer (nullptr); }

        void setMeasurer (te::LevelMeasurer* m)
        {
            if (measurer != nullptr)
                measurer->removeClient (client);

            measurer = m;

            if (measurer != nullptr)
                measurer->addClient (client);

            level = peak = -100.0f;
            repaint();
        }

        void refresh()
        {
            float now = -100.0f;

            if (measurer != nullptr)
                for (int c = 0; c < 2; ++c)
                    now = juce::jmax (now, client.getAndClearAudioLevel (c).dB);

            level = juce::jmax (now, level - 1.6f, -100.0f);
            const auto time = juce::Time::getMillisecondCounter();

            if (now >= peak || time - peakTime > 3000)
            {
                peak = juce::jmax (now, -100.0f);
                peakTime = time;
            }

            const auto text = peak <= -60.0f ? juce::String ("--") : juce::String (peak, 1);

            if (const int lit = columnsFor (level); std::exchange (shownLit, lit) != lit || text != shownText)
            {
                shownText = text;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            const auto r = getLocalBounds().toFloat();
            surface::display (g, r, 8.0f);
            const bool low = r.getHeight() < 76.0f;
            const float radius = juce::jmin (r.getWidth() * 0.42f, r.getHeight() * (low ? 0.86f : 0.74f));
            const juce::Point<float> centre (r.getCentreX(), r.getY() + 10.0f + radius);

            for (int i = 0; i < columns; ++i)
            {
                const float db = first + (last - first) * (float) i / (float) (columns - 1);
                const auto c = db > 0.0f ? colours::record : db > -12.0f ? colours::warning : colours::play;
                g.setColour (i < shownLit ? theme::lit (c) : colours::dotOff.brighter (0.12f));
                const float angle = juce::degreesToRadians (-78.0f + 156.0f * (float) i / (float) (columns - 1));

                for (float inset : { 0.0f, 6.0f })
                    g.fillEllipse (juce::Rectangle<float> (4.2f, 4.2f).withCentre (centre.getPointOnCircumference (radius - inset, angle)));
            }

            dots::text (g, shownText, r.withTrimmedTop (r.getHeight() * 0.5f).withTrimmedBottom (low ? 6.0f : 10.0f), 2.0f,
                        peak > 0.0f ? theme::lit (colours::record) : colours::displayText, juce::Justification::centred, juce::Colour());

            if (low)
                return;

            g.setColour (colours::displayDim);
            g.setFont (fonts::mono (10.5f));
            const auto labels = getLocalBounds().reduced (8, 4).removeFromBottom (13);
            g.drawText (juce::String ((int) first), labels, juce::Justification::centredLeft);
            g.drawText ("+" + juce::String ((int) last), labels, juce::Justification::centredRight);
        }

    private:
        static constexpr int columns = 23;
        static constexpr float first = -40.0f, last = 3.0f;

        static int columnsFor (float db)    { return db < first ? 0 : juce::jlimit (0, columns, 1 + (int) ((db - first) / (last - first) * (float) (columns - 1))); }

        te::LevelMeasurer* measurer = nullptr;
        te::LevelMeasurer::Client client;
        float level = -100.0f, peak = -100.0f;
        juce::uint32 peakTime = 0;
        int shownLit = 0;
        juce::String shownText { "--" };
    };

    GuitarView& view;
    ListenButton listen;
    Arc meter;
    std::unique_ptr<ParameterControl> volume;
    juce::Rectangle<int> titleArea, noteArea;
    juce::String latency { "-" };
    bool warning = false, hasInput = true;
};

//==============================================================================
/** Una cassa con i suoi altoparlanti e il microfono davanti al primo, da trascinare tra centro e bordo. */
class CabinetPicture final : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    explicit CabinetPicture (devices::CabinetDevice& c) : cabinet (c), keepAlive (&c)
    {
        setTooltip ("Trascina il microfono: al centro del cono il suono brilla, sul bordo si scurisce");
        change.setBaseColour (juce::Colour (0xff464a54));
        change.setTextColour (juce::Colour (0xfff4f5f6));
        change.setTooltip ("Scegli un'altra cassa, o importa la risposta di una vera");
        change.onClick = [this] { showMenu(); };
        addAndMakeVisible (change);
    }

    ~CabinetPicture() override      { endGesture(); }

    std::function<void()> onOpen;       ///< clic fuori dal cono
    std::function<void()> onImport;     ///< carica una risposta da un file

    void refresh()
    {
        const auto state = juce::String (cabinet.mic.getCurrentValue(), 2) + guitar::getModuleSummary (cabinet) + (cabinet.isEnabled() ? "1" : "0");

        if (state != shown)
        {
            shown = state;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const bool on = cabinet.isEnabled();
        gear::covering (g, getLocalBounds().toFloat());
        const auto front = frontArea();
        gear::cloth (g, front, 9.0f, true);

        for (int i = 0, n = numSpeakers(); i < n; ++i)
            gear::speaker (g, speakerArea (i), ! on);

        const auto cone = speakerArea (0);
        const auto mic = micPosition();
        const auto light = on ? gear::amber : juce::Colour (0xff8b8f98);
        g.setColour (light.withAlpha (0.45f));
        const float dashes[] = { 3.0f, 3.0f };
        g.drawDashedLine ({ cone.getCentre(), { cone.getRight(), cone.getCentreY() } }, dashes, 2, 1.3f);

        if (on)
        {
            g.setGradientFill ({ light.withAlpha (0.35f), mic, light.withAlpha (0.0f), mic.translated (20.0f, 0.0f), true });
            g.fillEllipse (juce::Rectangle<float> (40.0f, 40.0f).withCentre (mic));
        }

        g.setColour (juce::Colour (0xff101114));
        g.fillEllipse (juce::Rectangle<float> (20.0f, 20.0f).withCentre (mic));
        g.setColour (light);
        g.drawEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre (mic), 4.0f);

        auto text = footerArea().withTrimmedRight (change.isVisible() ? change.getWidth() + 8 : 0);
        g.setColour (juce::Colour (0xfff4f5f6));
        g.setFont (fonts::ui (13.0f, fonts::Weight::semibold));
        const float m = cabinet.mic.getCurrentValue();
        const auto position = ! on ? juce::String ("Cassa spenta") : m < 2.0f ? juce::String ("Microfono al centro") : m > 8.0f ? juce::String ("Microfono sul bordo")
                                                                                    : juce::String::fromUTF8 ("Microfono a met\xc3\xa0 cono");
        text = text.withSizeKeepingCentre (text.getWidth(), 34);
        g.drawText (guitar::getModuleSummary (cabinet), text.removeFromTop (18), juce::Justification::centredLeft, true);
        g.setColour (juce::Colour (0xffb4b8c0));
        g.setFont (fonts::ui (11.5f));
        g.drawText (position, text, juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        // Dove la scritta non ci sta resta la freccia
        const bool wide = getWidth() >= 200;
        change.setButtonText (wide ? "Cambia" : "");
        change.setIcon (wide ? Icon() : icons::chevron (0));
        change.setBounds (footerArea().removeFromRight (wide ? 74 : 28).withSizeKeepingCentre (wide ? 74 : 28, 28));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! speakerArea (0).expanded (8.0f).contains (e.position))
            return;

        cabinet.edit.getUndoManager().beginNewTransaction ("Microfono");
        before = cabinet.mic.getCurrentExplicitValue();
        dragging = true;
        cabinet.mic.parameterChangeGestureBegin();
        mouseDrag (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging)
            return;

        const auto cone = speakerArea (0);
        cabinet.mic.setParameter (juce::jlimit (0.0f, 10.0f, (e.position.x - cone.getCentreX()) / (cone.getWidth() * travel) * 10.0f), juce::sendNotification);
        refresh();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragging)
            endGesture();
        else if (! e.mods.isPopupMenu() && onOpen != nullptr)
            onOpen();
    }

private:
    static constexpr float travel = 0.46f;
    static constexpr int footer = 54;

    juce::Rectangle<float> frontArea() const        { return getLocalBounds().toFloat().withTrimmedBottom ((float) footer).reduced (14.0f, 0.0f).withTrimmedTop (14.0f); }
    juce::Rectangle<int> footerArea() const         { return getLocalBounds().removeFromBottom (footer + 1).reduced (16, 0); }

    int numSpeakers() const
    {
        const auto name = cabinet.usesImported() ? juce::String() : cabinet.model.getCurrentValueAsString();
        return name.startsWith ("2x") ? 2 : name.startsWith ("4x") ? 4 : 1;
    }

    /** Affiancati, o a due a due quando lo spazio e' piu' alto che largo. */
    juce::Rectangle<float> speakerArea (int index) const
    {
        const auto r = frontArea().reduced (8.0f);
        const int n = numSpeakers();
        const int columns = n == 4 ? 2 : n == 2 && r.getWidth() >= r.getHeight() * 0.9f ? 2 : 1, rows = (n + columns - 1) / columns;
        const float w = r.getWidth() / (float) columns, h = r.getHeight() / (float) rows, size = juce::jmin (w - 6.0f, h - 4.0f, 210.0f);
        return juce::Rectangle<float> (r.getX() + w * (float) (index % columns), r.getY() + h * (float) (index / columns), w, h).withSizeKeepingCentre (size, size);
    }

    juce::Point<float> micPosition() const
    {
        const auto c = speakerArea (0);
        return c.getCentre().translated (c.getWidth() * travel * cabinet.mic.getCurrentValue() / 10.0f, 0.0f);
    }

    void showMenu()
    {
        juce::PopupMenu m;
        const auto& names = cabinet.model.spec.choices;
        const int imported = names.size() - 1;

        for (int i = 0; i <= imported; ++i)
            if (i < imported || cabinet.getImportedName().isNotEmpty())
                m.addItem (i == imported ? cabinet.getImportedName() : names[i], true, cabinet.model.getChoice() == i,
                           [p = keepAlive, i] { changeParameter (dynamic_cast<devices::CabinetDevice&> (*p).model, (float) i, "Cassa"); });

        m.addSeparator();
        m.addItem ("Importa la risposta di una cassa (IR)...", [safe = juce::Component::SafePointer (this)] { if (safe != nullptr && safe->onImport != nullptr) safe->onImport(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (change));
    }

    void endGesture()
    {
        if (std::exchange (dragging, false))
        {
            cabinet.mic.parameterChangeGestureEnd();
            parameters::recordChange (cabinet.mic, before);
        }
    }

    devices::CabinetDevice& cabinet;
    te::Plugin::Ptr keepAlive;
    FlatButton change { "Cambia", 12.0f };
    juce::String shown;
    float before = 0.0f;
    bool dragging = false;
};

//==============================================================================
/** Il modulo scelto, in grande. Un ampli e' una testata con la sua cassa accanto; gli altri moduli
    aprono qui tutti i loro controlli. */
class GuitarView::ModulePanel final : public juce::Component
{
public:
    explicit ModulePanel (GuitarView& v) : view (v)
    {
        power.onClick = headPower.onClick = [this]
        {
            if (plugin == nullptr || ! view.canEdit())
                return;

            plugin->edit.getUndoManager().beginNewTransaction ("Accendi o spegni " + guitar::getModuleName (*plugin));
            plugin->setEnabled (! plugin->isEnabled());
        };

        remove.onClick = [this] { view.removeModule (plugin); };

        openWindow.setBaseColour (colours::panelLight);
        openWindow.onClick = [this]
        {
            if (nam != nullptr)
                view.importModels();
            else if (plugin != nullptr)
                plugin->showWindowExplicitly();
        };

        back.setBaseColour (colours::panelLight);
        back.setIcon (icons::chevron (-1));
        back.setTooltip ("Torna all'ampli (Esc)");
        back.onClick = [this] { view.showAmp(); };

        more.setIconColour (juce::Colour (0xffb4b8c0));
        more.onClick = [this] { showHeadMenu(); };

        for (auto c : std::initializer_list<juce::Component*> { &power, &remove, &openWindow, &back, &headPower, &more })
            addChildComponent (c);
    }

    void setPlugin (te::Plugin* p)
    {
        if (p == plugin.get())
            return;

        // Prima i controlli, poi il device a cui sono attaccati
        voices.clear();
        controls.clear();
        visualiser.reset();
        picture.reset();
        tonePanel.reset();
        plugin = p;
        amp = dynamic_cast<devices::AmpDevice*> (p);
        nam = dynamic_cast<devices::NamDevice*> (p);

        if (p != nullptr)
            build();

        const bool head = isHead();
        power.setVisible (p != nullptr && ! head);
        remove.setVisible (p != nullptr && ! head);
        headPower.setVisible (head);
        more.setVisible (head);
        back.setVisible (p != nullptr && ! guitar::isAmp (*p));
        openWindow.setVisible (nam != nullptr || dynamic_cast<te::ExternalPlugin*> (p) != nullptr);
        openWindow.setButtonText (nam != nullptr ? "Importa un .nam" : "Apri la sua finestra");
        openWindow.setBaseColour (head ? juce::Colour (0xff464a54) : colours::panelLight);
        openWindow.setTextColour (head ? juce::Colour (0xfff4f5f6) : colours::textMid);
        resized();
        repaint();
    }

    void refresh()
    {
        if (plugin == nullptr)
            return;

        // Un suono di TONE3000 ha il suo pannello: se arriva o se ne va si ricostruisce
        if (guitar::getSource (*plugin).isValid() != (tonePanel != nullptr))
        {
            const auto p = plugin;
            setPlugin (nullptr);
            setPlugin (p.get());
        }

        // Anche la cassa accanto all'ampli puo' arrivare o andarsene
        if (isHead() && findCabinet() != pictured)
        {
            addPicture();
            resized();
            repaint();
        }

        for (auto& c : controls)
            c->refresh();

        if (visualiser != nullptr)
            visualiser->refresh();

        if (picture != nullptr)
            picture->refresh();

        for (int i = 0; i < (int) voices.size(); ++i)
            voices[(size_t) i]->setToggleState (amp->voice.getChoice() == i, juce::dontSendNotification);

        const bool on = plugin->isEnabled();
        power.setToggleState (on, juce::dontSendNotification);
        headPower.setToggleState (on, juce::dontSendNotification);

        if (const auto summary = guitar::getModuleSummary (*plugin) + (nam != nullptr ? nam->getProblem() : juce::String())
                                       + juce::String (guitar::getSource (*plugin).model.id);
            on != shownOn || summary != shownSummary)
        {
            shownOn = on;
            shownSummary = summary;
            updateTone();
            repaint();
        }

        if (const int h = juce::roundToInt (heat() * 24.0f); std::exchange (shownHeat, h) != h && isHead())
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        if (isHead())
            return paintHead (g);

        drawCard (g, getLocalBounds());

        if (plugin == nullptr)
        {
            g.setColour (colours::textDim);
            g.setFont (fonts::ui (13.0f));
            g.drawText ("Scegli un effetto, o aggiungine uno in fondo alla catena", getLocalBounds(), juce::Justification::centred);
            return;
        }

        surface::well (g, body.toFloat(), 10.0f);

        auto r = titleArea;
        const auto font = fonts::ui (17.0f, fonts::Weight::semibold);
        const auto name = guitar::getModuleName (*plugin);
        g.setFont (font);
        g.setColour (shownOn ? colours::text : colours::textDim);
        g.drawText (name, r.removeFromLeft (juce::jmin (r.getWidth() - 70, (int) textWidth (font, name) + 6)), juce::Justification::centredLeft, true);
        r.removeFromLeft (8);

        // Di un plugin si dice il formato, di un modulo spento che e' spento
        auto external = dynamic_cast<te::ExternalPlugin*> (plugin.get());

        if (const auto note = ! shownOn ? juce::String ("Spento") : external != nullptr ? external->desc.pluginFormatName : juce::String(); note.isNotEmpty())
        {
            const int w = (int) textWidth (fonts::ui (11.0f), note) + 16;
            auto badge = r.removeFromLeft (w).withSizeKeepingCentre (w, 20);
            g.setFont (fonts::ui (11.0f));
            g.setColour (colours::panelLight);
            g.fillRoundedRectangle (badge.toFloat(), 5.0f);
            g.setColour (colours::textMid);
            g.drawText (note, badge, juce::Justification::centred);
        }

        if (picture == nullptr && visualiser == nullptr && tonePanel == nullptr && nam != nullptr)
            paintModelName (g, screen.toFloat());
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && isHead())
            showHeadMenu();
    }

    void resized() override
    {
        if (isHead())
            return layoutHead();

        auto r = getLocalBounds().reduced (16, 12);
        auto header = r.removeFromTop (32);

        if (back.isVisible())
        {
            back.setBounds (header.removeFromLeft (78).withSizeKeepingCentre (78, 28));
            header.removeFromLeft (12);
        }

        remove.setBounds (header.removeFromRight (30).withSizeKeepingCentre (30, 30));
        power.setBounds (header.removeFromRight (30).withSizeKeepingCentre (30, 30));
        header.removeFromRight (8);

        if (openWindow.isVisible())
            openWindow.setBounds (header.removeFromRight (140).reduced (0, 2));

        titleArea = header;
        r.removeFromTop (10);
        body = r;
        r.reduce (12, 12);
        screen = {};

        if (picture != nullptr)
        {
            // La cassa sta di fianco, a tutta altezza
            picture->setBounds (r.removeFromLeft (juce::jlimit (150, 306, r.getWidth() * 4 / 10)));
            r.removeFromLeft (14);
        }

        // Le manopole stanno in basso, su tutte le righe che servono; sopra il disegno
        const int count = (int) controls.size();
        const bool named = nam != nullptr && tonePanel == nullptr;
        const bool hasPicture = visualiser != nullptr || tonePanel != nullptr || named;
        const int cellWidth = juce::jlimit (66, 104, r.getWidth() / juce::jmax (1, juce::jmin (count, 8)));
        const int perRow = juce::jmax (1, r.getWidth() / cellWidth);
        const int numRows = (count + perRow - 1) / perRow;
        const int maxRow = juce::jmin (112, (hasPicture ? r.getHeight() * 6 / 10 : r.getHeight()) / juce::jmax (1, numRows));
        const int rowHeight = juce::jmax (64, maxRow);
        auto knobs = hasPicture ? r.removeFromBottom (juce::jmin (r.getHeight(), rowHeight * numRows)) : r;
        r.removeFromBottom (10);

        for (int row = 0; row < numRows; ++row)
        {
            const int inRow = juce::jmin (perRow, count - row * perRow);
            auto line = knobs.removeFromTop (rowHeight).withSizeKeepingCentre (inRow * cellWidth, rowHeight);

            for (int i = 0; i < inRow; ++i)
                controls[(size_t) (row * perRow + i)]->setBounds (line.removeFromLeft (cellWidth).reduced (6, 2));
        }

        screen = r;
        const bool room = r.getHeight() > 50;

        if (tonePanel != nullptr)
        {
            tonePanel->setVisible (room);
            tonePanel->setBounds (r);
        }

        if (visualiser != nullptr)
        {
            visualiser->setVisible (room);
            visualiser->setBounds (r);
        }
    }

private:
    /** La spia e la levetta d'accensione della testata. */
    class HeadPower final : public juce::Button
    {
    public:
        HeadPower() : juce::Button ("Accendi o spegni l'ampli") { setTooltip (getName()); }

        void paintButton (juce::Graphics& g, bool, bool) override
        {
            const auto r = getLocalBounds().toFloat();
            const bool on = getToggleState();
            gear::jewel (g, { r.getCentreX(), r.getY() + r.getHeight() * 0.27f }, 16.0f, on);
            gear::toggle (g, juce::Rectangle<float> (12.0f, 26.0f).withCentre ({ r.getCentreX(), r.getY() + r.getHeight() * 0.73f }), on);
        }
    };

    bool isHead() const         { return plugin != nullptr && tonePanel == nullptr && guitar::isAmp (*plugin); }

    /** Quanto scaldano le valvole: piu' gain, piu' luce. */
    float heat() const
    {
        if (plugin == nullptr || ! plugin->isEnabled())
            return 0.0f;

        return amp != nullptr ? 0.25f + 0.75f * amp->gain.getCurrentNormalisedValue() : nam != nullptr && nam->hasModel() ? 0.6f : 0.0f;
    }

    void layoutHead()
    {
        auto r = getLocalBounds();

        if (picture != nullptr)
        {
            picture->setVisible (true);
            picture->setBounds (r.removeFromRight (juce::jlimit (168, 306, r.getWidth() * 345 / 1000)));
            r.removeFromRight (gap);
        }

        headArea = r;
        r = r.withTrimmedBottom (2).reduced (14, 0).withTrimmedTop (14).withTrimmedBottom (12);
        plateArea = r.removeFromBottom (juce::jlimit (92, 116, r.getHeight() * 4 / 10));
        screen = r;
        more.setBounds (screen.withTrimmedLeft (screen.getWidth() - 34).withHeight (30).translated (0, 4).withSizeKeepingCentre (26, 26));

        auto p = plateArea.reduced (12, 0);
        headPower.setBounds (p.removeFromLeft (32).withSizeKeepingCentre (32, juce::jmin (88, p.getHeight() - 8)));
        p.removeFromLeft (8);

        for (int i = 0, n = (int) controls.size(); i < n; ++i)
            controls[(size_t) i]->setBounds (p.getX() + p.getWidth() * i / n, p.getY() + 5, p.getWidth() / n, p.getHeight() - 9);

        // Display, descrizione e canali, al centro in altezza
        const bool low = screen.getHeight() < 140;
        const int display = low ? 36 : 46, note = low && ! voices.empty() ? 0 : 20, buttons = 32;
        auto left = screen.reduced (juce::jlimit (12, 24, screen.getWidth() / 24), 0);
        left = left.withSizeKeepingCentre (left.getWidth(), juce::jmin (left.getHeight(), display + note + 10 + buttons));
        nameArea = left.removeFromTop (display);
        noteArea = left.removeFromTop (note + 2);
        left.removeFromTop (8);
        voicesArea = left.withWidth (juce::jmin (left.getWidth(), 222)).withHeight (buttons);

        if (openWindow.isVisible())
            openWindow.setBounds (voicesArea.withWidth (132).withHeight (28));

        auto v = voicesArea.reduced (3);

        for (int i = 0; i < (int) voices.size(); ++i)
            voices[(size_t) i]->setBounds (v.removeFromLeft ((v.getWidth()) / ((int) voices.size() - i)));
    }

    void paintHead (juce::Graphics& g)
    {
        gear::covering (g, headArea.toFloat());
        gear::cloth (g, screen.toFloat(), 9.0f, false);

        // Pannello dei comandi
        const auto plate = plateArea.toFloat();
        juce::Path shape;
        shape.addRoundedRectangle (plate.getX(), plate.getY(), plate.getWidth(), plate.getHeight(), 9.0f, 9.0f, false, false, true, true);
        g.setGradientFill (juce::ColourGradient::vertical (gear::plate.brighter (0.12f), plate.getY(), gear::plate.darker (0.14f), plate.getBottom()));
        g.fillPath (shape);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillRect (plate.withHeight (1.0f));

        const auto name = guitar::getModuleSummary (*plugin);
        const auto problem = nam != nullptr ? nam->getProblem() : juce::String();
        const auto note = nam == nullptr ? juce::String ("Ampli di Ondaria") : problem.isNotEmpty() ? "Non suona: " + problem
                              : nam->hasModel() ? nam->getAbout() : juce::String ("Importa un file .nam, o scegline uno da Ampli");

        // Le valvole solo se c'e' posto accanto al nome
        const int valves = screen.getWidth() >= 430 ? 4 : screen.getWidth() >= 370 ? 2 : 0;
        const float valveHeight = juce::jmin (60.0f, (float) screen.getHeight() * 0.45f), valveWidth = valveHeight * 0.44f;
        const int valvesWidth = valves > 0 ? (int) ((float) valves * (valveWidth + 15.0f)) + 40 : 0;

        for (int i = 0; i < valves; ++i)
            gear::valve (g, { (float) screen.getRight() - 40.0f - (float) (valves - i) * (valveWidth + 15.0f) + 15.0f,
                              (float) screen.getCentreY() - valveHeight * 0.5f, valveWidth, valveHeight }, heat());

        const auto room = nameArea.withTrimmedRight (valves > 0 ? valvesWidth : 34);
        const float pitch = room.getHeight() >= 44 ? 3.0f : 2.4f;
        const auto shown = dots::fit (name, pitch, (float) room.getWidth() - 28.0f);
        const auto box = room.withWidth (juce::jlimit (juce::jmin (178, room.getWidth()), room.getWidth(), (int) dots::textWidth (shown, pitch) + 30)).toFloat();
        gear::screen (g, box, 8.0f);
        dots::text (g, shown, box.reduced (14.0f, 0.0f), pitch, shownOn ? juce::Colour (0xffffb765) : juce::Colour (0xff7a6650), juce::Justification::centredLeft, juce::Colour (0xff1d1e21));

        if (noteArea.getHeight() > 8)
        {
            g.setColour (problem.isNotEmpty() ? theme::fill (colours::warning) : juce::Colour (0xffb4b8c0));
            g.setFont (fonts::ui (12.0f));
            g.drawText (shownOn ? note : juce::String ("Spento: la chitarra passa pulita"), noteArea.withTrimmedRight (valvesWidth), juce::Justification::centredLeft, true);
        }

        if (! voices.empty())
        {
            g.setColour (juce::Colour (0xff1f2126));
            g.fillRoundedRectangle (voicesArea.toFloat(), 8.0f);
        }
    }

    void paintModelName (juce::Graphics& g, juce::Rectangle<float> r) const
    {
        if (r.getHeight() < 40.0f)
            return;

        surface::display (g, r, 8.0f);
        const auto problem = nam->getProblem();
        const auto name = guitar::getModuleSummary (*plugin);
        auto lines = r.reduced (16.0f, 8.0f).withSizeKeepingCentre (r.getWidth() - 32.0f, 52.0f);
        dots::text (g, dots::fit (name, 3.0f, lines.getWidth()), lines.removeFromTop (30.0f), 3.0f, theme::lit (view.track->getColour()), juce::Justification::centred, juce::Colour());
        g.setColour (problem.isNotEmpty() ? theme::lit (colours::warning) : colours::displayDim);
        g.setFont (fonts::ui (12.0f));
        g.drawText (problem.isNotEmpty() ? "Non suona: " + problem : nam->hasModel() ? nam->getAbout() : juce::String ("Importa un file .nam, o scegline uno da Effetti"),
                    lines, juce::Justification::centred, true);
    }

    void showHeadMenu()
    {
        juce::PopupMenu m;
        m.addItem (plugin->isEnabled() ? "Spegni l'ampli" : "Accendi l'ampli", [this] { headPower.onClick(); });
        m.addItem ("Importa un modello NAM...", [this] { view.importModels(); });
        m.addSeparator();
        m.addItem ("Togli dalla catena", [this] { view.removeModule (plugin); });
        m.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
    }

    void updateTone()
    {
        if (tonePanel != nullptr)
            tonePanel->setSource (guitar::getSource (*plugin), plugin->isEnabled(), nam != nullptr ? nam->getProblem() : juce::String());
    }

    /** La prima cassa della catena. */
    devices::CabinetDevice* findCabinet() const
    {
        for (auto p : modulesOf (view.track))
            if (auto cab = dynamic_cast<devices::CabinetDevice*> (p))
                return cab;

        return nullptr;
    }

    void addPicture()
    {
        picture.reset();
        pictured = findCabinet();

        if (pictured == nullptr)
            return;

        picture = std::make_unique<CabinetPicture> (*pictured);
        picture->onImport = [this] { view.importCabinet(); };
        picture->onOpen = [this, cab = pictured]
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer (&view), p = te::Plugin::Ptr (cab)]
            {
                if (safe != nullptr)
                    safe->select (p.get());
            });
        };
        addAndMakeVisible (*picture);
    }

    void build()
    {
        const auto colour = view.track->getColour();
        power.setActiveColour (colour);

        if (guitar::getSource (*plugin).isValid())
        {
            tonePanel = std::make_unique<TonePanel> (view.tones, view.toneImages, colour);
            tonePanel->onFailed = [this] (const tone3000::Status& s) { view.toneFailed (s); };
            tonePanel->onModelChosen = [this] (const tone3000::Tone& t, const tone3000::Model& m)
            {
                if (view.canEdit())
                    view.loadTone (t, m, plugin.get());
            };
            addAndMakeVisible (*tonePanel);
            updateTone();
        }

        const auto addControl = [&] (te::AutomatableParameter::Ptr p)
        {
            auto c = std::make_unique<ParameterControl> (p, te::RackType::Ptr());

            if (isHead())
                c->setHardware (gear::ink);
            else
                c->setLarge (true);

            c->setColour (colour);
            addAndMakeVisible (*c);
            controls.push_back (std::move (c));
        };

        if (amp != nullptr)
        {
            for (int i = 0; i < amp->voice.spec.choices.size(); ++i)
            {
                auto b = std::make_unique<FlatButton> (amp->voice.spec.choices[i], 12.0f);
                b->setOnColours (gear::amber, colours::ink);
                b->setTextColour (juce::Colour (0xffb4b8c0));
                b->onClick = [this, i] { changeParameter (amp->voice, (float) i, "Voce dell'ampli"); };
                addAndMakeVisible (*b);
                voices.push_back (std::move (b));
            }

            for (auto p : { &amp->gain, &amp->bass, &amp->mid, &amp->treble, &amp->presence, &amp->master })
                addControl (p);
        }

        if (nam != nullptr)
            for (auto p : { &nam->input, &nam->bass, &nam->mid, &nam->treble, &nam->level, &nam->normalise })
                addControl (p);

        if (isHead())
            return addPicture();

        if (nam != nullptr)
            return;

        if (auto cab = dynamic_cast<devices::CabinetDevice*> (plugin.get()))
        {
            picture = std::make_unique<CabinetPicture> (*cab);
            picture->onImport = [this] { view.importCabinet(); };
            addAndMakeVisible (*picture);
        }

        if (tonePanel == nullptr)
            visualiser = DeviceVisualiser::create (*plugin, colour);

        if (visualiser != nullptr)
            addAndMakeVisible (*visualiser);

        // Un plugin esterno puo' averne centinaia: i primi, il resto nella sua finestra
        for (auto p : plugin->getAutomatableParameters())
            if ((int) controls.size() < 16 && (picture == nullptr || p != &dynamic_cast<devices::CabinetDevice&> (*plugin).model))
                addControl (p);     // il tipo di cassa si sceglie gia' con Cambia
    }

    GuitarView& view;
    te::Plugin::Ptr plugin;
    devices::AmpDevice* amp = nullptr;
    devices::NamDevice* nam = nullptr;
    IconButton power { "Accendi o spegni il modulo", icons::power() }, remove { "Togli il modulo dalla catena", icons::close() },
               more { "Altre azioni", icons::more() };
    HeadPower headPower;
    FlatButton openWindow { "Apri la sua finestra", 12.0f }, back { "Ampli", 12.0f };
    std::vector<std::unique_ptr<FlatButton>> voices;
    std::vector<std::unique_ptr<ParameterControl>> controls;
    std::unique_ptr<DeviceVisualiser> visualiser;
    std::unique_ptr<CabinetPicture> picture;
    devices::CabinetDevice* pictured = nullptr;         ///< solo per confronto: potrebbe non esserci piu'
    std::unique_ptr<TonePanel> tonePanel;
    juce::Rectangle<int> titleArea, body, screen, voicesArea, headArea, plateArea, nameArea, noteArea;
    juce::String shownSummary;
    bool shownOn = true;
    int shownHeat = -1;
};

//==============================================================================
/** La catena: i moduli in fila, da trascinare per cambiare l'ordine. Ogni effetto ha una scheda con
    il suo colore, il suo grafico e le manopole che contano; ampli e cassa, che stanno in grande qui
    sopra, solo un segnaposto. */
class GuitarView::ChainStrip final : public juce::Component
{
public:
    explicit ChainStrip (GuitarView& v) : view (v)
    {
        viewport.setViewedComponent (&row, false);
        viewport.setScrollBarsShown (false, true);
        viewport.setScrollBarThickness (8);
        addAndMakeVisible (viewport);
        row.strip = this;
        row.addAndMakeVisible (addButton);
        addButton.onClick = [this] { view.showPedalMenu (addButton); };
    }

    /** Rifa' le schede se i moduli sono cambiati; il modulo scelto resta lo stesso, o torna l'ampli. */
    void refresh()
    {
        const auto modules = modulesOf (view.track);
        bool same = modules.size() == cards.size();

        for (int i = 0; same && i < cards.size(); ++i)
            same = cards[i]->plugin.get() == modules[i] && cards[i]->isUpToDate();

        if (! same && dragging == nullptr)
        {
            const int oldIndex = selectedIndex();
            cards.clear();

            for (auto p : modules)
            {
                auto* c = cards.add (new Card (*this, p));
                row.addAndMakeVisible (c);
            }

            if (! modules.contains (selected.get()))
            {
                // L'ampli e' il cuore del suono: se c'e', si riparte da lui
                te::Plugin* next = view.track != nullptr ? guitar::getAmp (*view.track) : nullptr;
                select (next != nullptr ? next : modules[juce::jlimit (0, juce::jmax (0, modules.size() - 1), oldIndex)].get());
            }

            resized();
            repaint();
        }

        for (auto* c : cards)
            c->refresh();
    }

    void clear()
    {
        cards.clear();
        select (nullptr);
    }

    void select (te::Plugin* p)
    {
        selected = p;
        view.panel->setPlugin (p);
        row.repaint();

        for (auto* c : cards)
            if (c->plugin == selected)
                viewport.setViewPosition (juce::jlimit (juce::jmax (0, c->getRight() + margin - viewport.getWidth()), juce::jmax (0, c->getX() - margin), viewport.getViewPositionX()), 0);
    }

    te::Plugin* getSelected() const     { return selected.get(); }

    void paint (juce::Graphics& g) override
    {
        surface::well (g, getLocalBounds().toFloat(), cardRadius);
    }

    void resized() override
    {
        viewport.setBounds (getLocalBounds().reduced (4, 0));
        const int n = cards.size(), available = viewport.getWidth() - 2 * margin;
        int wanted = addWidth;

        for (auto* c : cards)
            wanted += c->getWantedWidth();

        // Prima si stringono un poco le schede, poi si scorre
        const float scale = juce::jlimit (0.86f, 1.0f, (float) (available - n * minLink) / (float) juce::jmax (1, wanted));
        const int content = juce::roundToInt ((float) wanted * scale);
        const int link = juce::jlimit (minLink, 40, (available - content) / juce::jmax (1, n));
        const int total = content + n * link + 2 * margin;
        const bool scrolls = total > viewport.getWidth();
        row.setSize (juce::jmax (viewport.getWidth(), total), getHeight() - (scrolls ? 8 : 0));

        const int top = 11, height = row.getHeight() - top - (scrolls ? 4 : 8);
        int x = juce::jmax (margin, (row.getWidth() - total) / 2 + margin);

        for (auto* c : cards)
        {
            const int w = juce::roundToInt ((float) c->getWantedWidth() * scale);
            const juce::Rectangle<int> area (x, top, w, height);

            if (c != dragging)
                c->setBounds (area);
            else
                c->setTopLeftPosition (c->getX(), area.getY());

            x += w + link;
        }

        addButton.setBounds (x, top, juce::roundToInt ((float) addWidth * scale), height);
        row.repaint();
    }

private:
    static constexpr int margin = 20, minLink = 16, addWidth = 76, partWidth = 84, cardWidth = 160, wideWidth = 200;

    /** Sotto le schede: il percorso del segnale, dall'ingresso all'uscita. */
    struct Row final : public juce::Component
    {
        ChainStrip* strip = nullptr;

        void paint (juce::Graphics& g) override
        {
            float x = 2.0f;

            for (auto* c : strip->cards)
            {
                link (g, x, (float) c->getX(), (float) c->getBounds().getCentreY());
                x = (float) c->getRight();
            }

            link (g, x, (float) strip->addButton.getX(), (float) strip->addButton.getBounds().getCentreY());
        }

        static void link (juce::Graphics& g, float x0, float x1, float y)
        {
            if (x1 - x0 < 6.0f)
                return;

            g.setColour (colours::textMid);
            g.fillRect (x0, y - 1.0f, x1 - x0 - 3.0f, 2.0f);
            juce::Path arrow;
            arrow.addTriangle (x1 - 7.0f, y - 4.5f, x1 - 7.0f, y + 4.5f, x1 - 1.0f, y);
            g.fillPath (arrow);
        }
    };

    class AddButton final : public juce::Button
    {
    public:
        AddButton() : juce::Button ("Aggiungi un effetto") { setTooltip ("Aggiunge un effetto alla catena"); }

        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            surface::stripes (g, getLocalBounds().toFloat().reduced (1.0f), cardRadius, over);
            auto c = getLocalBounds().withSizeKeepingCentre (getWidth(), 44);
            icons::draw (g, icons::plus(), c.removeFromTop (20).withSizeKeepingCentre (15, 15).toFloat(), over ? colours::text : colours::textMid);
            g.setColour (over ? colours::text : colours::textMid);
            g.setFont (fonts::ui (12.0f, fonts::Weight::medium));
            g.drawText ("Effetto", c, juce::Justification::centred, false);
        }
    };

    class Card final : public juce::Component,
                       public juce::SettableTooltipClient
    {
    public:
        Card (ChainStrip& s, te::Plugin* p) : strip (s), plugin (p), part (isRigPart (*p)), modelKey (key())
        {
            if (part)
            {
                setTooltip ("Clic per vederlo qui sopra, clic sulla spia per accenderlo o spegnerlo, trascina per cambiare l'ordine");
                return;
            }

            effect = gear::effectFor (*p);
            setTooltip (effect.about + ". Clic per tutti i controlli, clic sulla spia per accenderlo o escluderlo, trascina per cambiare l'ordine");

            if (! hasImage())
                graph = DeviceVisualiser::create (*p, effect.colour);

            if (dynamic_cast<devices::NamDevice*> (p) != nullptr)
                graph.reset();      // il suo disegno e' il nome, che sta gia' qui

            if (graph != nullptr)
            {
                // Sull'EQ si trascinano i punti; gli altri lasciano passare il clic alla scheda
                graph->setCompact (true);
                graph->setInterceptsMouseClicks (dynamic_cast<te::EqualiserPlugin*> (p) != nullptr, false);
                addAndMakeVisible (*graph);
            }

            for (auto& control : effect.controls)
            {
                auto c = std::make_unique<ParameterControl> (control.param, te::RackType::Ptr());
                c->setTitle (control.name);
                addAndMakeVisible (*c);
                controls.push_back (std::move (c));
            }

            updateState();
        }

        bool isPart() const             { return part; }
        int getWantedWidth() const      { return part ? partWidth : controls.size() > 2 ? wideWidth : cardWidth; }

        /** Falso se il modello caricato e' passato da effetto ad ampli o viceversa. */
        bool isUpToDate() const         { return part == isRigPart (*plugin) && modelKey == key(); }

        void refresh()
        {
            const auto now = guitar::getModuleSummary (*plugin) + (plugin->isEnabled() ? "+" : "-");

            if (std::exchange (shown, now) != now)
                updateState();

            for (auto& c : controls)
                c->refresh();

            if (graph != nullptr && graph->isVisible())
                graph->refresh();
        }

        void paint (juce::Graphics& g) override
        {
            const bool on = plugin->isEnabled();
            const auto area = getLocalBounds().toFloat();
            const auto colour = part ? gear::amber : effect.colour;
            surface::panel (g, area, cardRadius);

            if (strip.selected == plugin)
                surface::ring (g, area.withTrimmedBottom (4.0f).reduced (1.5f, 0.0f), cardRadius, colour, 2.0f);
            else if (isMouseOver (true) || strip.dragging == this)
            {
                g.setColour (colours::textDim);
                g.drawRoundedRectangle (area.withTrimmedBottom (4.0f).reduced (2.0f, 0.5f), cardRadius, 1.0f);
            }

            surface::led (g, ledCentre(), 12.0f, colour, on);
            part ? paintPart (g, on) : paintEffect (g, on);
        }

        void resized() override
        {
            if (part)
                return;

            auto r = getLocalBounds().withTrimmedBottom (4).reduced (11, 9);
            header = r.removeFromTop (30);
            r.removeFromTop (7);

            if (const int n = (int) controls.size(); n > 0)
            {
                // Il nome e il valore si leggono sempre; il grafico prende quello che resta
                auto knobs = r.removeFromBottom (juce::jlimit (54, 68, r.getHeight() * 55 / 100));
                r.removeFromBottom (6);

                for (int i = 0; i < n; ++i)
                    controls[(size_t) i]->setBounds (knobs.getX() + knobs.getWidth() * i / n, knobs.getY(), knobs.getWidth() / n, knobs.getHeight());
            }

            display = r;

            if (graph != nullptr)
                graph->setBounds (display);
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            setMouseCursor (switchArea().contains (e.position) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }

        void mouseEnter (const juce::MouseEvent&) override      { repaint(); }
        void mouseExit (const juce::MouseEvent&) override       { repaint(); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            pressed = false;

            if (e.mods.isPopupMenu())
                return showMenu();

            if (switchArea().contains (e.position))
                return toggle();

            pressed = true;
            startX = getX();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! pressed || std::abs (e.getDistanceFromDragStartX()) < 6)
                return;

            if (strip.dragging == nullptr)
            {
                if (! strip.view.canEdit())
                {
                    pressed = false;
                    return;
                }

                strip.dragging = this;
                toFront (false);
            }

            setTopLeftPosition (startX + e.getDistanceFromDragStartX(), getY());
            strip.moveWhileDragging (*this);
            strip.row.repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (strip.dragging == this)
                strip.endDrag (*this);
            else if (pressed)
                strip.select (plugin.get());

            pressed = false;
        }

        ChainStrip& strip;
        te::Plugin::Ptr plugin;

    private:
        juce::String key() const        { return juce::String (guitar::getSource (*plugin).model.id); }
        bool hasImage() const           { return guitar::getSource (*plugin).isValid(); }

        /** Escluso: niente grafico e manopole spente, ma ancora da regolare. */
        void updateState()
        {
            const bool on = plugin->isEnabled();

            if (graph != nullptr)
                graph->setVisible (on);

            for (size_t i = 0; i < controls.size(); ++i)
            {
                controls[i]->setColour (on ? effect.controls[i].colour : colours::textDim);
                controls[i]->setAlpha (on ? 1.0f : 0.7f);
            }

            repaint();
        }

        void toggle()
        {
            if (! strip.view.canEdit())
                return;

            plugin->edit.getUndoManager().beginNewTransaction ("Accendi o spegni " + guitar::getModuleName (*plugin));
            plugin->setEnabled (! plugin->isEnabled());
            refresh();
        }

        void showMenu()
        {
            juce::PopupMenu m;
            m.addSectionHeader (guitar::getModuleName (*plugin));
            m.addItem ("Apri i controlli", [this] { strip.select (plugin.get()); });
            m.addItem (plugin->isEnabled() ? "Escludi" : "Accendi", [this] { toggle(); });
            m.addSeparator();
            m.addItem ("Togli dalla catena", [this] { strip.view.removeModule (plugin); });
            m.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
        }

        juce::Rectangle<float> switchArea() const   { return juce::Rectangle<float> (32.0f, 32.0f).withCentre (ledCentre()); }
        juce::Point<float> ledCentre() const        { return { (float) getWidth() - (part ? 17.0f : 19.0f), part ? 17.0f : 23.0f }; }

        void paintPart (juce::Graphics& g, bool on)
        {
            const bool isCabinet = dynamic_cast<devices::CabinetDevice*> (plugin.get()) != nullptr;
            auto c = getLocalBounds().withTrimmedBottom (4).withSizeKeepingCentre (getWidth() - 12, 74).translated (0, 6);
            icons::draw (g, isCabinet ? icons::space() : icons::amp(), c.removeFromTop (34).withSizeKeepingCentre (27, 27).toFloat(), on ? colours::text : colours::textDim);
            g.setColour (on ? colours::text : colours::textMid);
            g.setFont (fonts::ui (13.0f, fonts::Weight::semibold));
            g.drawText (isCabinet ? "Cabinet" : "Ampli", c.removeFromTop (20), juce::Justification::centred, false);
            g.setColour (colours::textMid);
            g.setFont (fonts::ui (11.0f));
            g.drawText (on ? guitar::getModuleSummary (*plugin) : juce::String ("Escluso"), c, juce::Justification::centred, true);
        }

        void paintEffect (juce::Graphics& g, bool on)
        {
            // Simbolo su una piastrella del suo colore; escluso, la piastrella si spegne ma il colore resta
            auto r = header;
            const auto tile = r.removeFromLeft (30).toFloat();
            const auto fill = theme::fill (effect.colour);
            g.setColour (on ? fill : fill.withAlpha (0.16f));
            g.fillRoundedRectangle (tile, 8.0f);

            if (! on)
            {
                g.setColour (theme::line (effect.colour).withAlpha (0.7f));
                g.drawRoundedRectangle (tile.reduced (0.75f), 8.0f, 1.5f);
            }

            icons::draw (g, effect.icon, tile.withSizeKeepingCentre (17.0f, 17.0f), on ? theme::textOn (effect.colour) : theme::line (effect.colour));

            r = r.withTrimmedLeft (8).withTrimmedRight (18);
            g.setColour (on ? colours::text : colours::textMid);
            g.setFont (fonts::ui (13.0f, fonts::Weight::semibold));
            g.drawFittedText (guitar::getModuleName (*plugin), r.removeFromTop (16), juce::Justification::centredLeft, 1, 0.8f);
            g.setColour (colours::textMid);
            g.setFont (fonts::ui (11.0f));
            g.drawText (on ? effect.role : juce::String ("Escluso"), r, juce::Justification::centredLeft, true);

            if (display.isEmpty() || (graph != nullptr && graph->isVisible()))
                return;

            const auto area = display.toFloat();

            if (! on)
            {
                surface::stripes (g, area, 7.0f);
                g.setColour (theme::fill (effect.colour).withAlpha (0.12f));
                g.fillRoundedRectangle (area, 7.0f);
                return;
            }

            if (hasImage())
            {
                // Un pedale di TONE3000 mostra la sua immagine, e il marchio che chiedono
                const auto& source = guitar::getSource (*plugin);
                tones::drawPicture (g, area, 7.0f, source.tone, strip.view.toneImages.get (source.tone.imageUrl, true));
                tones::drawMark (g, area.reduced (3.0f).removeFromBottom ((float) tones::markHeight).withWidth ((float) tones::markWidth));
                return;
            }

            // Senza un grafico: di quale modello si tratta
            surface::display (g, area, 7.0f);
            g.setColour (colours::displayText);
            g.setFont (fonts::ui (12.0f, fonts::Weight::medium));
            g.drawFittedText (guitar::getModuleSummary (*plugin), area.reduced (7.0f, 3.0f).toNearestInt(), juce::Justification::centred, 2, 0.85f);
        }

        const bool part;
        const juce::String modelKey;
        gear::Effect effect;
        std::vector<std::unique_ptr<ParameterControl>> controls;
        std::unique_ptr<DeviceVisualiser> graph;
        juce::Rectangle<int> header, display;
        juce::String shown;
        int startX = 0;
        bool pressed = false;
    };

    int selectedIndex() const
    {
        for (int i = 0; i < cards.size(); ++i)
            if (cards[i]->plugin == selected)
                return i;

        return -1;
    }

    /** Le altre schede fanno posto a quella trascinata. */
    void moveWhileDragging (Card& c)
    {
        const int from = cards.indexOf (&c);
        int to = 0;

        for (auto* other : cards)
            if (other != &c && other->getBounds().getCentreX() < c.getBounds().getCentreX())
                ++to;

        if (to != from)
        {
            cards.move (from, to);
            resized();
        }
    }

    void endDrag (Card& c)
    {
        dragging = nullptr;
        const int to = cards.indexOf (&c);

        if (view.track != nullptr && modulesOf (view.track).indexOf (c.plugin.get()) != to)
        {
            view.track->edit.getUndoManager().beginNewTransaction ("Sposta " + guitar::getModuleName (*c.plugin));
            guitar::moveModule (*view.track, *c.plugin, to);
        }

        resized();
        repaint();
    }

    GuitarView& view;
    juce::Viewport viewport;
    Row row;
    AddButton addButton;
    juce::OwnedArray<Card> cards;
    Card* dragging = nullptr;
    te::Plugin::Ptr selected;
};

//==============================================================================
GuitarView::GuitarView (te::Engine& e)
    : engine (e), tones (tone3000::Client::getDefaultConfig (e)), toneImages (tones), browser (e), toneList (tones, toneImages),
      previousButton ("Preset precedente", icons::chevron (-1)), nextButton ("Preset successivo", icons::chevron (1)),
      saveButton ("Salva il preset", icons::folder()),
      compactButton ("Finestra compatta: resta sopra alle altre", icons::miniWindow()),
      liveButton (juce::String::fromUTF8 ("Modalit\xc3\xa0 live a schermo intero (F11)"), icons::expand()),
      title (std::make_unique<PresetDisplay>()), tuner (std::make_unique<TunerStrip>()),
      input (std::make_unique<InputColumn> (*this)), output (std::make_unique<OutputColumn> (*this)),
      panel (std::make_unique<ModulePanel> (*this)), chain (std::make_unique<ChainStrip> (*this)),
      setup (e), recordBar (e), live (*this)
{
    for (auto* b : { &previousButton, &nextButton, &saveButton, &compactButton, &liveButton })
        b->setDrawsBackground (true);

    previousButton.onClick = [this] { stepSound (-1); };
    nextButton.onClick = [this] { stepSound (1); };
    saveButton.onClick = [this] { showSaveMenu(); };
    compactButton.onClick = [this] { showCompactWindow (compact == nullptr); };
    liveButton.onClick = [this] { setLive (true); };
    tuner->onToggleMute = [this] { toggleMute(); };
    title->onClick = [this] { showSoundsMenu(); };
    variants.onChosen = [this] (int i) { chooseVariant (i); };
    variants.onCleared = [this] (int i) { clearVariant (i); };
    recordBar.getSounds = [this]() -> const std::vector<guitar::Sound>& { return browser.getSounds(); };

    browser.onSoundChosen = [this] (const guitar::Sound& s) { chooseSound (s); };
    browser.onSoundMenu = [this] (const guitar::Sound& s, juce::Point<int> p) { showSoundMenu (s, p); };
    browser.onAddModule = [this] (const juce::String& type) { addModule (type); };
    browser.onImportCabinet = [this] { importCabinet(); };
    browser.onSetup = [this] { showSetup (true); };
    browser.onImportModels = [this] { importModels(); };
    browser.onModelChosen = [this] (const juce::File& f) { chooseModel (f); };
    browser.onModelMenu = [this] (const juce::File& f, juce::Point<int> p) { showModelMenu (f, p); };
    browser.onCabinetChosen = [this] (const juce::File& f) { chooseCabinet (f); };
    browser.onVoiceChosen = [this] (int voice)
    {
        if (! canEdit())
            return;

        edit->getUndoManager().beginNewTransaction ("Voce dell'ampli");
        guitar::useBuiltInAmp (*track, voice);
        chain->refresh();
        select (guitar::getAmp (*track));
    };
    browser.onStatus = [this] (const juce::String& s) { status (s); };

    browser.setTonesAvailable (tones.isAvailable());
    browser.onBrowseTones = [this] (const juce::String& format, const juce::String& gears) { browseTones (format, gears); };
    browser.waiting.onReopen = [this] { tones.reopenBrowser(); };
    browser.waiting.onCancel = [this] { tones.cancelChoosing(); browser.setWaiting (false); };
    toneImages.onLoaded = [this] { repaint(); };
    toneList.onBrowse = [this] { chooseTone(); };
    toneList.onClose = [this] { showTones (false); };
    toneList.onSignedOut = [this] { welcomeToTones(); };
    toneList.onChosen = [this] (const tone3000::Tone& t) { loadTone (t, {}); };
    toneWelcome.onClose = [this] { toneWelcome.setVisible (false); };
    toneWelcome.onContinue = [this] { toneWelcome.setVisible (false); chooseTone(); };

    setup.onPlay = [this] (const GuitarPreferences& p) { play (p, true); };
    setup.onExplore = [this] (const GuitarPreferences& p) { play (p, false); };
    setup.onShowAudioSettings = [this] { if (onShowAudioSettings) onShowAudioSettings(); };
    recordBar.onStatus = [this] (const juce::String& s) { notice (s); };
    recordBar.onProblem = [this] (const juce::String& s) { notice (s); problem (s); };

    for (auto c : std::initializer_list<juce::Component*> { &browser, &previousButton, &nextButton, &saveButton, &compactButton, &liveButton, title.get(), &variants, tuner.get(),
                                                            input.get(), output.get(), panel.get(), chain.get(), &recordBar })
        addAndMakeVisible (c);

    addChildComponent (toneList);
    addChildComponent (setup);
    addChildComponent (toneWelcome);

    // Un clic nel vuoto non deve portare la tastiera nella ricerca: spazio e Tab restano dell'app
    setWantsKeyboardFocus (true);
    trackChanged();
}

GuitarView::~GuitarView()
{
    compact.reset();
    setEdit (nullptr);
}

void GuitarView::setEdit (te::Edit* e)
{
    edit = e;
    track = nullptr;
    trackPtr = nullptr;
    settingUp = false;
    setup.setEdit (e);
    trackChanged();

    // Aprendo un progetto la chitarra non parte da sola, a meno di suonare in cuffia
    if (edit != nullptr && recorder != nullptr)
        if (auto t = guitar::findTrack (*edit); t != nullptr && guitar::isListening (*t) && ! GuitarPreferences::load (engine).headphones)
            guitar::setListening (*recorder, *t, false);

    if (edit != nullptr && isShowing())
        timerCallback();
}

void GuitarView::setRecorder (recording::Recorder* r)       { recorder = r; }

void GuitarView::visibilityChanged()
{
    // Fuori vista non serve consumare: la traccia vive lo stesso
    updateTimer();

    if (isVisible())
    {
        browser.rebuild();
        timerCallback();

        if (track != nullptr && onTrackShown)
            onTrackShown (track);
    }
}

void GuitarView::updateTimer()
{
    if (isVisible() || compact != nullptr || live.isVisible())
        startTimerHz (30);
    else
        stopTimer();
}

void GuitarView::timerCallback()
{
    // La traccia puo' nascere e sparire anche altrove, o con annulla
    if (auto now = edit != nullptr ? guitar::findTrack (*edit) : nullptr; now != track)
    {
        track = now;
        trackPtr = now;
        trackChanged();

        if (track != nullptr && onTrackShown)
            onTrackShown (track);
    }

    if (setup.isShowing())
        setup.refresh();

    if (auto c = compact != nullptr ? dynamic_cast<GuitarCompact*> (compact->getContentComponent()) : nullptr)
        c->refresh();

    if (live.isVisible())
        return live.refresh();

    if (track == nullptr || settingUp || ! isVisible())
        return;

    ++tick;
    recordBar.setHasInput (guitar::getInputDevice (*track) != nullptr);
    recordBar.refresh();
    input->refresh();
    output->refresh();
    chain->refresh();
    panel->refresh();

    if (tick % 2 == 0)
        tuner->refresh (track);

    // L'impronta della catena costa poco, ma non serve trenta volte al secondo
    if (tick % 8 == 0)
    {
        title->set (guitar::getSoundName (*track), guitar::isSoundModified (*track));
        variants.refresh (track);
        browser.refresh();

        double ms = getDeviceLatencyMs != nullptr ? getDeviceLatencyMs() : 0.0;
        const bool running = ms > 0.0;

        for (auto p : track->pluginList.getPlugins())
            if (p->isEnabled())
                ms += p->getLatencySeconds() * 1000.0;

        if (const auto text = running ? juce::String (ms, 1) + " ms" : juce::String ("-"); text != latencyText)
        {
            latencyText = text;
            output->setLatency (text);
        }
    }
}

void GuitarView::trackChanged()
{
    chain->clear();
    live.trackChanged();

    if (auto c = compact != nullptr ? dynamic_cast<GuitarCompact*> (compact->getContentComponent()) : nullptr)
        c->trackChanged();

    // Senza chitarra la finestra piccola non ha niente da mostrare: torna quella grande
    if (compact != nullptr && getGuitar() == nullptr)
    {
        compact.reset();
        updateTimer();

        if (onCompactChanged)
            onCompactChanged (false);
    }

    output->setTrack (track);
    browser.setTrack (track);
    recordBar.setTrack (track, recorder);
    variants.refresh (track);
    input->refresh();
    tuner->refresh (track);

    const bool ready = track != nullptr && ! settingUp;

    updateVisibility();

    if (! ready && edit != nullptr)
    {
        auto p = GuitarPreferences::load (engine);

        if (track != nullptr)
        {
            p.input = recording::getInput (*track);
            p.sound = guitar::getSoundName (*track);
        }

        setup.begin (p);
    }

    setup.setVisible (! ready);

    if (ready)
        title->set (guitar::getSoundName (*track), guitar::isSoundModified (*track));

    resized();
    repaint();
}

void GuitarView::updateVisibility()
{
    const bool ready = track != nullptr && ! settingUp;

    if (! ready)
    {
        showingTones = false;
        toneWelcome.setVisible (false);
    }

    for (auto c : std::initializer_list<juce::Component*> { &previousButton, &nextButton, &saveButton, &compactButton, &liveButton, title.get(), tuner.get(), &browser })
        c->setVisible (ready);

    for (auto c : std::initializer_list<juce::Component*> { input.get(), output.get(), panel.get(), chain.get(), &recordBar })
        c->setVisible (ready && ! showingTones);

    toneList.setVisible (ready && showingTones);
}

void GuitarView::play (const GuitarPreferences& p, bool withInput)
{
    if (edit == nullptr || recorder == nullptr)
        return;

    p.save (engine);
    edit->getUndoManager().beginNewTransaction ("Prepara la chitarra");
    const bool isNew = guitar::findTrack (*edit) == nullptr;
    auto t = guitar::ensureTrack (*edit);

    if (t == nullptr)
        return status ("Non riesco a creare la traccia della chitarra");

    recording::setInput (*t, p.input);

    // Rifacendo i tre passi su una chitarra gia' pronta, il suono cambia solo se se ne sceglie un altro
    if (isNew || guitar::getSoundName (*t) != p.sound)
        for (auto& s : guitar::getFactorySounds())
            if (s.name == p.sound)
                [[maybe_unused]] auto r = guitar::applySound (*t, s);

    // Dalle casse la chitarra puo' fischiare: si parte piano, e si torna al volume normale con le cuffie
    if (auto fader = t->getVolumePlugin())
    {
        constexpr float quiet = -24.0f;

        if (! p.headphones && ! guitar::isListening (*t) && fader->getVolumeDb() > quiet)
            fader->setVolumeDb (quiet);
        else if (p.headphones && std::abs (fader->getVolumeDb() - quiet) < 0.1f)
            fader->setVolumeDb (0.0f);
    }

    if (withInput)
        guitar::setListening (*recorder, *t, true);

    showSetup (false);
    timerCallback();

    if (! withInput)
        return status (juce::String::fromUTF8 ("Prova pure preset, ampli ed effetti. Per suonare premi Configura audio"));

    confirmListening (p.headphones ? "Suona: la chitarra passa da " + guitar::getSoundName (*t)
                                   : juce::String::fromUTF8 ("Suona: il volume \xc3\xa8 basso. Alzalo piano da Uscita, e se fischia abbassa"));
}

void GuitarView::confirmListening (const juce::String& success, int attempts)
{
    // Il motore collega l'ingresso poco dopo: si dice che funziona solo quando e' vero
    juce::Timer::callAfterDelay (150, [safe = juce::Component::SafePointer (this), success, attempts]
    {
        if (safe == nullptr || safe->track == nullptr || ! guitar::isListening (*safe->track))
            return;

        const bool running = safe->getDeviceLatencyMs == nullptr || safe->getDeviceLatencyMs() > 0.0;

        if (running && guitar::isHeard (*safe->track))
            return safe->status (success);

        if (attempts > 0)
            return safe->confirmListening (success, attempts - 1);

        safe->status (guitar::getInputDevice (*safe->track) == nullptr ? juce::String::fromUTF8 ("L'ingresso della chitarra non c'\xc3\xa8 pi\xc3\xb9: premi Configura audio")
                      : ! running ? juce::String::fromUTF8 ("La scheda audio \xc3\xa8 ferma, la chitarra non si sente: controlla le impostazioni audio")
                                  : juce::String::fromUTF8 ("L'ascolto non \xc3\xa8 partito: spegni e riaccendi Ascolto, o controlla le impostazioni audio"));
    });
}

void GuitarView::showSetup (bool show)
{
    settingUp = show;
    trackChanged();
}

bool GuitarView::toggleRecording()
{
    if (track == nullptr || settingUp)
        return false;

    recordBar.toggle();
    return true;
}

bool GuitarView::canEdit()
{
    if (track == nullptr)
        return false;

    if (freeze::isFrozen (*track))
    {
        notice (freezeui::frozenNotice (*track));
        return false;
    }

    return true;
}

void GuitarView::status (const juce::String& s)
{
    if (onStatus)
        onStatus (s);
}

void GuitarView::problem (const juce::String& s)
{
    if (onProblem)
        onProblem (s);
}

void GuitarView::notice (const juce::String& s)
{
    status (s);
    live.showMessage (s);

    if (auto c = compact != nullptr ? dynamic_cast<GuitarCompact*> (compact->getContentComponent()) : nullptr)
        c->showMessage (s);
}

/** Un gesto da palco: non entra nell'annulla. */
void GuitarView::toggleMute()
{
    if (auto t = track != nullptr ? guitar::getTuner (*track) : nullptr)
        t->setMuted (! t->isMuted());
}

void GuitarView::setLive (bool on)
{
    if (on == live.isVisible() || (on && getGuitar() == nullptr))
        return;

    if (onLiveChanged)
        onLiveChanged (on);

    updateTimer();

    if (on)
        live.refresh();
}

void GuitarView::showCompactWindow (bool show)
{
    if (show == (compact != nullptr) || (show && getGuitar() == nullptr))
        return;

    if (show)
    {
        compact = GuitarCompact::createWindow (*this);
        updateTimer();
        timerCallback();
    }
    else
    {
        // Lo chiede un pulsante della finestra stessa: si chiude quando il clic e' finito
        juce::MessageManager::callAsync ([w = std::shared_ptr<juce::DocumentWindow> (std::move (compact))] {});
        compact = nullptr;
        updateTimer();
    }

    if (onCompactChanged)
        onCompactChanged (show);
}

void GuitarView::select (te::Plugin* p)      { chain->select (p); }

//==============================================================================
void GuitarView::chooseSound (const guitar::Sound& s)
{
    if (! canEdit())
        return;

    edit->getUndoManager().beginNewTransaction ("Preset: " + s.name);
    const auto r = guitar::applySound (*track, s);
    title->set (guitar::getSoundName (*track), guitar::isSoundModified (*track));
    r.wasOk() ? status ("Preset: " + s.name) : notice (r.getErrorMessage());
}

void GuitarView::chooseVariant (int index)
{
    if (! canEdit() || index == guitar::getVariant (*track))
        return;

    const auto letter = juce::String::charToString ((juce::juce_wchar) ('A' + index));
    const bool isNew = ! guitar::hasVariant (*track, index);
    edit->getUndoManager().beginNewTransaction ("Variante " + letter);
    const auto r = guitar::useVariant (*track, index);
    title->set (guitar::getSoundName (*track), guitar::isSoundModified (*track));
    variants.refresh (track);

    if (r.failed())
        notice (r.getErrorMessage());
    else
        status (isNew ? "Variante " + letter + ": parte dal suono di adesso, cambialo come vuoi"
                      : "Variante " + letter + ": " + guitar::getSoundName (*track));
}

void GuitarView::clearVariant (int index)
{
    if (! canEdit() || index == guitar::getVariant (*track) || ! guitar::hasVariant (*track, index))
        return;

    juce::PopupMenu m;
    m.addItem ("Svuota la variante " + juce::String::charToString ((juce::juce_wchar) ('A' + index)), [this, index]
    {
        if (! canEdit())
            return;

        edit->getUndoManager().beginNewTransaction ("Svuota variante");
        guitar::clearVariant (*track, index);
        variants.refresh (track);
    });
    m.showMenuAsync (juce::PopupMenu::Options());
}

void GuitarView::stepSound (int direction)
{
    const auto& sounds = browser.getSounds();

    if (track == nullptr || sounds.empty())
        return;

    const auto current = guitar::getSoundName (*track);
    const int count = (int) sounds.size();
    int index = direction > 0 ? -1 : count;

    for (int i = 0; i < count; ++i)
        if (sounds[(size_t) i].name == current)
        {
            index = i;
            break;
        }

    chooseSound (guitar::Sound (sounds[(size_t) ((index + direction + count) % count)]));
}

void GuitarView::showSoundsMenu()
{
    if (track == nullptr)
        return;

    juce::PopupMenu m;
    const auto current = guitar::getSoundName (*track);
    bool factory = false;

    for (auto& s : browser.getSounds())
    {
        if (s.isFactory() && ! std::exchange (factory, true) && m.getNumItems() > 0)
            m.addSeparator();

        m.addItem (s.name, true, s.name == current, [this, s] { chooseSound (s); });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (title.get()));
}

void GuitarView::showSaveMenu()
{
    if (track == nullptr)
        return;

    juce::PopupMenu m;
    const auto name = guitar::getSoundName (*track);

    if (name.isNotEmpty() && guitar::getSoundFile (engine, name).existsAsFile())
        m.addItem ("Salva \"" + name + "\"", guitar::isSoundModified (*track), false, [this, name] { saveSound (name, true); });

    m.addItem ("Salva come nuovo preset...", [this] { askSoundName(); });
    m.addSeparator();
    m.addItem ("Apri la cartella dei preset", [this]
    {
        auto folder = guitar::getSoundsFolder (engine);
        folder.createDirectory();
        folder.revealToUser();
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (saveButton));
}

void GuitarView::showSoundMenu (const guitar::Sound& s, juce::Point<int> position)
{
    if (s.isFactory())
        return;

    juce::PopupMenu m;
    m.addItem ("Mostra il file", [s] { s.file.revealToUser(); });
    m.addItem ("Elimina...", [this, s]
    {
        ask ("Eliminare il preset?", "\"" + s.name + juce::String::fromUTF8 ("\" non sar\xc3\xa0 pi\xc3\xb9 disponibile in nessun progetto. "
                                                                   "Quelli che lo usano gi\xc3\xa0 non cambiano."), "Elimina", [this, s]
        {
            const bool done = s.file.moveToTrash() || s.file.deleteFile();
            browser.rebuild();
            status (done ? "Preset eliminato: " + s.name : "Non riesco a eliminare " + s.file.getFullPathName());
        });
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ position.x, position.y, 1, 1 }));
}

void GuitarView::askSoundName()
{
    auto* window = new juce::AlertWindow ("Salva il preset", "Nome del preset:", juce::MessageBoxIconType::NoIcon, this);
    const auto current = guitar::getSoundName (*track);
    window->addTextEditor ("nome", guitar::getSoundFile (engine, current).existsAsFile() ? current : juce::String());
    window->addButton ("Salva", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Annulla", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<GuitarView> (this), window] (int result)
    {
        if (safe != nullptr && result == 1)
            safe->saveSound (window->getTextEditorContents ("nome"), false);
    }), true);

    if (auto* editor = window->getTextEditor ("nome"))
        editor->grabKeyboardFocus();
}

void GuitarView::saveSound (const juce::String& name, bool replace)
{
    if (track == nullptr)
        return;

    if (const auto file = guitar::getSoundFile (engine, name); ! replace && file.existsAsFile())
        return ask ("Sostituire il preset?", juce::String::fromUTF8 ("Esiste gi\xc3\xa0 un preset \"") + file.getFileNameWithoutExtension() + "\".",
                    "Sostituisci", [this, name] { saveSound (name, true); });

    edit->getUndoManager().beginNewTransaction ("Salva preset");
    const auto r = guitar::saveSound (*track, name);
    browser.rebuild();
    title->set (guitar::getSoundName (*track), guitar::isSoundModified (*track));
    status (r.wasOk() ? "Preset salvato: " + guitar::getSoundName (*track) : r.getErrorMessage());
}

void GuitarView::ask (const juce::String& heading, const juce::String& message, const juce::String& action, std::function<void()> onYes)
{
    auto* window = new juce::AlertWindow (heading, message, juce::MessageBoxIconType::NoIcon, this);
    window->addButton (action, 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Annulla", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<GuitarView> (this), onYes] (int result)
    {
        if (safe != nullptr && result == 1)
            onYes();
    }), true);
}

void GuitarView::addModule (const juce::String& type)
{
    if (! canEdit())
        return;

    edit->getUndoManager().beginNewTransaction ("Aggiungi modulo");

    if (auto p = guitar::addModule (*track, type))
    {
        chain->refresh();
        select (p.get());
        status ("Aggiunto " + guitar::getModuleName (*p) + ". Trascinalo nella catena per spostarlo");
    }
}

void GuitarView::removeModule (te::Plugin::Ptr p)
{
    if (p == nullptr || ! canEdit())
        return;

    // Chi lo chiede e' un pulsante del modulo stesso: si aspetta che il clic sia finito
    juce::MessageManager::callAsync ([p]
    {
        p->edit.getUndoManager().beginNewTransaction ("Togli " + guitar::getModuleName (*p));
        p->deleteFromParent();
    });
    status ("Tolto " + guitar::getModuleName (*p) + ". Ctrl+Z per rimetterlo");
}

void GuitarView::showPedalMenu (juce::Component& target)
{
    juce::PopupMenu m;

    for (auto& pedal : GuitarBrowser::getPedalTypes())
        m.addItem (pedal.name, [this, type = juce::String (pedal.type)] { addModule (type); });

    m.addSeparator();
    m.addItem ("Pedali NAM...", [this] { browser.showPedals(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target).withDeletionCheck (*this));
}

void GuitarView::showAmp()
{
    if (auto amp = track != nullptr ? guitar::getAmp (*track) : nullptr)
        select (amp);
}

bool GuitarView::keyPressed (const juce::KeyPress& key)
{
    auto open = chain->getSelected();

    // 1-4: le varianti
    if (const int n = (int) key.getTextCharacter() - '1'; n >= 0 && n < guitar::numVariants && ! key.getModifiers().isCommandDown()
                                                            && track != nullptr && ! settingUp && ! showingTones)
    {
        chooseVariant (n);
        return true;
    }

    if (key != juce::KeyPress::escapeKey || track == nullptr || settingUp || showingTones || open == nullptr || guitar::isAmp (*open))
        return false;

    showAmp();
    return true;
}

void GuitarView::importCabinet()
{
    if (! canEdit())
        return;

    chooser = std::make_unique<juce::FileChooser> ("Importa un cabinet", juce::File::getSpecialLocation (juce::File::userHomeDirectory),
                                                   "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& c)
    {
        if (c.getResult() == juce::File() || ! canEdit())
            return;

        chooseCabinet (c.getResult());
    });
}

void GuitarView::chooseCabinet (const juce::File& file)
{
    if (! canEdit())
        return;

    edit->getUndoManager().beginNewTransaction ("Importa cabinet");
    te::Plugin::Ptr module;
    const auto r = guitar::useCabinetFile (*track, file, &module);

    if (r.failed())
        return problem (r.getErrorMessage());

    chain->refresh();
    select (module.get());
    status ("Cabinet in uso: " + guitar::getModuleSummary (*module));
}

void GuitarView::chooseModel (const juce::File& file)
{
    if (! canEdit())
        return;

    edit->getUndoManager().beginNewTransaction ("Modello NAM");
    te::Plugin::Ptr module;
    const auto r = guitar::useNamModel (*track, file, &module);

    if (r.failed())
        return problem (r.getErrorMessage());

    chain->refresh();
    select (module.get());

    auto& nam = dynamic_cast<devices::NamDevice&> (*module);
    status (guitar::getModuleSummary (nam) + (nam.includesCabinet() ? juce::String::fromUTF8 (": ha gi\xc3\xa0 la sua cassa, il cabinet \xc3\xa8 spento")
                                   : nam.needsCabinet() || nam.isPedal() ? juce::String (" in uso")
                                   : juce::String::fromUTF8 (": il file non dice se la cassa \xc3\xa8 compresa. Se suona cupo, spegni il cabinet")));
}

void GuitarView::importModels()
{
    if (! canEdit())
        return;

    chooser = std::make_unique<juce::FileChooser> ("Importa modelli NAM", juce::File::getSpecialLocation (juce::File::userHomeDirectory), "*.nam;*.zip");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& c)
    {
        if (c.getResults().isEmpty())
            return;

        const auto r = namlibrary::import (engine, c.getResults());
        browser.rebuild();

        if (r.files.empty())
            return status ("Nessun modello NAM in " + r.rejected.joinIntoString (", "));

        chooseModel (r.files.front());

        // Con un file solo basta il messaggio di chooseModel
        if (r.files.size() > 1 || ! r.rejected.isEmpty())
            status (juce::String (r.files.size()) + (r.files.size() == 1 ? " modello" : " modelli") + " in libreria"
                     + (r.rejected.isEmpty() ? juce::String() : ". Non sono modelli NAM: " + r.rejected.joinIntoString (", ")));
    });
}

//==============================================================================
void GuitarView::browseTones (const juce::String& format, const juce::String& gears)
{
    toneFormat = format;
    toneGears = gears;

    if (tones.isSignedIn())
        showTones (true);
    else
        welcomeToTones();
}

void GuitarView::welcomeToTones()
{
    showTones (false);
    toneWelcome.setVisible (true);
    toneWelcome.toFront (true);
    toneWelcome.grabKeyboardFocus();
}

void GuitarView::showTones (bool show)
{
    showingTones = show;
    updateVisibility();

    if (show && toneList.isVisible())
    {
        toneList.open();
        toneList.grabKeyboardFocus();
    }
}

void GuitarView::chooseTone()
{
    browser.setWaiting (true);
    tones.chooseInBrowser (toneFormat, toneGears, [safe = juce::Component::SafePointer (this)] (const tone3000::Status& s, const tone3000::Tone& tone)
    {
        // Annullata: se nel frattempo ne e' partita un'altra si aspetta quella
        if (safe == nullptr || (s.cancelled && safe->tones.isChoosing()))
            return;

        safe->browser.setWaiting (false);

        if (! s.ok())
            return safe->toneFailed (s);

        if (auto window = safe->getTopLevelComponent())
            window->toFront (true);

        safe->loadTone (tone, {});
    });
}

void GuitarView::toneFailed (const tone3000::Status& s)
{
    if (s.signedOut)
    {
        notice (juce::String::fromUTF8 ("L'accesso a TONE3000 \xc3\xa8 scaduto: rifallo per continuare"));
        welcomeToTones();
    }
    else if (s.error.isNotEmpty())
    {
        notice (s.error);
    }
}

void GuitarView::loadTone (const tone3000::Tone& tone, const tone3000::Model& model, te::Plugin* replacing)
{
    toneList.setLoading (tone.id);
    status ("Scarico " + tone.title + " di " + tone.creator.name + " da TONE3000...");
    tones.download (tone, model, [safe = juce::Component::SafePointer (this), tone, module = te::Plugin::Ptr (replacing)] (const tone3000::Status& s, const juce::File& file)
    {
        if (safe == nullptr)
            return;

        safe->toneList.setLoading (0);

        if (! s.ok())
            return safe->toneFailed (s);

        safe->browser.rebuild();

        if (module == nullptr)
        {
            safe->showTones (false);
            tone.isCabinet() ? safe->chooseCabinet (file) : safe->chooseModel (file);
            return;
        }

        // Un altro modello dello stesso suono: cambia solo il modulo da cui e' stato chiesto
        if (! safe->canEdit() || ! guitar::getModules (*safe->track).contains (module.get()))
            return;

        safe->edit->getUndoManager().beginNewTransaction ("Modello di " + tone.title);
        const auto r = guitar::replaceFile (*module, file);
        safe->status (r.wasOk() ? tone.title + ": " + guitar::getSource (*module).model.name : r.getErrorMessage());
    });
}

void GuitarView::showModelMenu (const juce::File& file, juce::Point<int> position)
{
    juce::PopupMenu m;
    m.addItem ("Mostra il file", [file] { file.revealToUser(); });
    m.addItem ("Togli dalla libreria...", [this, file]
    {
        ask ("Togliere il modello?", "\"" + file.getFileNameWithoutExtension() + juce::String::fromUTF8 ("\" non sar\xc3\xa0 pi\xc3\xb9 in elenco. "
                                                                                 "Progetti e suoni che lo usano non cambiano."), "Togli", [this, file]
        {
            const bool done = namlibrary::remove (file);
            browser.rebuild();
            status (done ? "Modello tolto: " + file.getFileNameWithoutExtension() : "Non riesco a eliminare " + file.getFullPathName());
        });
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ position.x, position.y, 1, 1 }));
}

//==============================================================================
void GuitarView::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
}

void GuitarView::resized()
{
    auto r = getLocalBounds();
    setup.setBounds (r);
    toneWelcome.setBounds (r.withTrimmedLeft (metrics::browserWidth));
    browser.setBounds (r.removeFromLeft (metrics::browserWidth));

    r.reduce (13, 11);
    auto header = r.removeFromTop (headerHeight);
    const int headerWidth = header.getWidth();
    const auto square = [] (juce::Rectangle<int> a) { return a.withSizeKeepingCentre (36, 36); };
    previousButton.setBounds (square (header.removeFromLeft (36)));
    header.removeFromLeft (6);
    title->setBounds (header.removeFromLeft (juce::jlimit (190, 340, headerWidth * 29 / 100)).reduced (0, 2));
    header.removeFromLeft (6);
    nextButton.setBounds (square (header.removeFromLeft (36)));
    header.removeFromLeft (6);
    saveButton.setBounds (square (header.removeFromLeft (36)));
    liveButton.setBounds (square (header.removeFromRight (36)));
    header.removeFromRight (6);
    compactButton.setBounds (square (header.removeFromRight (36)));
    header.removeFromRight (8);
    tuner->setBounds (header.removeFromRight (juce::jlimit (200, 310, headerWidth * 266 / 1000)));
    header.removeFromRight (10);
    header.removeFromLeft (10);
    variants.setBounds (header.removeFromLeft (juce::jmin (200, header.getWidth())).reduced (0, 2));

    r.removeFromTop (gap);
    toneList.setBounds (r);

    // Nelle finestre basse si stringono barra e catena, mai la testata sotto il leggibile
    recordBar.setBounds (r.removeFromBottom (juce::jlimit (108, recordHeight, r.getHeight() / 5)));
    r.removeFromBottom (gap);
    chain->setBounds (r.removeFromBottom (juce::jlimit (168, boardHeight, r.getHeight() * 42 / 100)));
    r.removeFromBottom (gap);
    input->setBounds (r.removeFromLeft (inputWidth));
    r.removeFromLeft (gap);
    output->setBounds (r.removeFromRight (outputWidth));
    r.removeFromRight (gap);
    panel->setBounds (r);
}

} // namespace sonora
