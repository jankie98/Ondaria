/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarView.h"
#include "DeviceVisualiser.h"
#include "FreezeUI.h"
#include "GuitarGear.h"
#include "MidiMapView.h"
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
    constexpr int gap = 10, sideWidth = 136, boardHeight = 236, recordHeight = 138, headerHeight = 40;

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
            // In poco spazio i segni si toccherebbero
            if (db == -12 && meter.getHeight() < 80)
                continue;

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
        meter.setBounds (r.withSizeKeepingCentre (14, juce::jmin (r.getHeight(), 260)));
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
/** Ascolto, livello e volume di quello che esce, disposti come nella colonna Ingresso. */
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
        drawMeterScale (g, meter.getBounds(), meter.getRight() + 8);
        g.setFont (fonts::ui (11.0f));
        g.setColour (warning ? theme::readable (colours::warning) : colours::textMid);
        g.drawFittedText (! hasInput ? juce::String ("Serve un ingresso")
                          : warning  ? juce::String ("L'ampli non si sente") : "Ritardo " + latency,
                          noteArea, juce::Justification::centred, 1, 0.9f);
    }

    void resized() override
    {
        // Le stesse misure dell'ingresso: pulsante, livello e manopola restano alla stessa altezza
        auto r = getLocalBounds().reduced (10, 12);
        titleArea = r.removeFromTop (18);
        r.removeFromTop (8);
        listen.setBounds (r.removeFromTop (30));
        r.removeFromTop (8);
        const int knob = juce::jlimit (36, 52, (r.getHeight() - 32) / 3);

        if (auto area = r.removeFromBottom (32 + knob); volume != nullptr)
            volume->setBounds (area.expanded (0, 3));   // la manopola grande come il trim

        noteArea = r.removeFromBottom (20).expanded (6, 0);
        r.removeFromBottom (2);
        meter.setBounds (r.withSizeKeepingCentre (14, juce::jmin (r.getHeight(), 260)));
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
            const auto fill = on ? gear::amber : juce::Colour();

            if (isEnabled())
            {
                surface::raised (g, r.toFloat(), metrics::radius + 1.0f, over, down, fill);
            }
            else
            {
                g.setColour (colours::outline);
                g.drawRoundedRectangle (r.toFloat().reduced (1.0f), metrics::radius, 1.0f);
            }

            const auto ink = ! isEnabled() ? colours::textDim : on ? theme::textOn (gear::amber) : colours::text;
            const auto font = fonts::ui (12.0f, fonts::Weight::semibold);
            const juce::String label = on ? "Ascolto attivo" : isEnabled() ? "Accendi Ascolto" : "Ascolto";
            auto c = r.withSizeKeepingCentre ((int) textWidth (font, label) + 23, r.getHeight());
            icons::draw (g, icons::headphones(), c.removeFromLeft (14).withSizeKeepingCentre (14, 14).toFloat(), ink);
            g.setColour (ink);
            g.setFont (font);
            g.drawText (label, c.withTrimmedLeft (7), juce::Justification::centredLeft, false);
        }
    };

    GuitarView& view;
    ListenButton listen;
    LevelMeter meter;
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
        change.setBaseColour (colours::panelLight);
        change.setTextColour (colours::text);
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

        g.setColour (colours::display);
        g.fillEllipse (juce::Rectangle<float> (20.0f, 20.0f).withCentre (mic));
        g.setColour (light);
        g.drawEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre (mic), 4.0f);

        auto text = footerArea().withTrimmedRight (change.isVisible() ? change.getWidth() + 8 : 0);
        g.setColour (colours::text);
        g.setFont (fonts::ui (13.0f, fonts::Weight::semibold));
        const float m = cabinet.mic.getCurrentValue();
        const auto position = ! on ? juce::String ("Cassa spenta") : m < 2.0f ? juce::String ("Microfono al centro") : m > 8.0f ? juce::String ("Microfono sul bordo")
                                                                                    : juce::String::fromUTF8 ("Microfono a met\xc3\xa0 cono");
        text = text.withSizeKeepingCentre (text.getWidth(), 34);
        g.drawText (guitar::getModuleSummary (cabinet), text.removeFromTop (18), juce::Justification::centredLeft, true);
        g.setColour (colours::textMid);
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
/** L'ampli della catena, nella riga in alto accanto al preset: i canali e le sue azioni. Dove lo
    spazio e' poco, e con un modello NAM, e' un solo pulsante con l'elenco. */
class GuitarView::AmpBar final : public juce::Component
{
public:
    explicit AmpBar (GuitarView& v) : view (v)
    {
        list.setTooltip ("L'ampli: canale e altre azioni");
        list.onClick = [this] { showMenu (list); };
        more.onClick = [this] { showMenu (more); };
        addChildComponent (list);
        addChildComponent (more);
    }

    /** Dal timer della vista. Dice se l'ampli e' cambiato, e quindi la larghezza che gli serve. */
    bool refresh (te::AudioTrack* track)
    {
        auto now = track != nullptr ? guitar::getAmp (*track) : nullptr;
        const bool changed = now != plugin.get();

        if (changed)
        {
            voices.clear();
            plugin = now;
            amp = dynamic_cast<devices::AmpDevice*> (now);

            for (int i = 0; amp != nullptr && i < amp->voice.spec.choices.size(); ++i)
            {
                auto b = std::make_unique<FlatButton> (amp->voice.spec.choices[i], 12.0f);
                b->setOnColours (gear::amber, colours::ink);
                b->setTextColour (colours::textMid);
                b->onClick = [this, i] { chooseVoice (i); };
                addChildComponent (*b);
                voices.push_back (std::move (b));
            }

            resized();
        }

        for (int i = 0; i < (int) voices.size(); ++i)
            voices[(size_t) i]->setToggleState (amp->voice.getChoice() == i, juce::dontSendNotification);

        list.setButtonText (plugin != nullptr ? guitar::getModuleSummary (*plugin) : juce::String());
        list.setTooltip (view.getModelInfo (plugin));
        return changed;
    }

    bool hasAmp() const                 { return plugin != nullptr; }

    /** Quanto spazio vuole, con o senza tutti i canali in vista. */
    int widthFor (bool open) const      { return plugin == nullptr ? 0 : open && amp != nullptr ? 256 : open ? 150 : 104; }

    void paint (juce::Graphics& g) override
    {
        if (isOpen())
            surface::well (g, voicesArea().toFloat(), 8.0f);
    }

    void resized() override
    {
        const bool open = isOpen();
        list.setVisible (plugin != nullptr && ! open);
        list.setBounds (getLocalBounds());
        more.setVisible (open);
        more.setBounds (getLocalBounds().removeFromRight (30).withSizeKeepingCentre (28, 28));
        auto r = voicesArea().reduced (3);

        for (int i = 0; i < (int) voices.size(); ++i)
        {
            voices[(size_t) i]->setVisible (open);
            voices[(size_t) i]->setBounds (r.removeFromLeft (r.getWidth() / ((int) voices.size() - i)));
        }
    }

private:
    bool isOpen() const                             { return amp != nullptr && getWidth() >= 220; }
    juce::Rectangle<int> voicesArea() const         { return getLocalBounds().withTrimmedRight (34); }

    void chooseVoice (int i)
    {
        if (amp != nullptr)
            changeParameter (amp->voice, (float) i, "Voce dell'ampli");
    }

    void showMenu (juce::Component& target)
    {
        if (plugin == nullptr)
            return;

        juce::PopupMenu m;

        if (amp != nullptr && ! isOpen())
        {
            for (int i = 0; i < amp->voice.spec.choices.size(); ++i)
                m.addItem (amp->voice.spec.choices[i], true, amp->voice.getChoice() == i, [this, i] { chooseVoice (i); });

            m.addSeparator();
        }

        view.addAmpItems (m, plugin);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target).withDeletionCheck (*this));
    }

    GuitarView& view;
    te::Plugin::Ptr plugin;
    devices::AmpDevice* amp = nullptr;
    std::vector<std::unique_ptr<FlatButton>> voices;
    MenuButton list;
    IconButton more { "Altre azioni", icons::more() };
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

        for (auto c : std::initializer_list<juce::Component*> { &power, &remove, &openWindow, &back, &headPower })
            addChildComponent (c);
    }

    void setPlugin (te::Plugin* p)
    {
        if (p == plugin.get())
            return;

        // Prima i controlli, poi il device a cui sono attaccati
        controls.clear();
        controlParams.clear();
        visualiser.reset();
        picture.reset();
        tonePanel.reset();
        plugin = p;
        amp = dynamic_cast<devices::AmpDevice*> (p);
        nam = dynamic_cast<devices::NamDevice*> (p);

        if (p != nullptr)
            build();

        for (auto* b : std::initializer_list<juce::Component*> { &power, &headPower })
            midiui::mark (*b, p != nullptr ? midimap::targets::power (*p) : juce::String());

        const bool head = isHead();
        power.setVisible (p != nullptr && ! head);
        remove.setVisible (p != nullptr && ! head);
        headPower.setVisible (head);
        back.setVisible (p != nullptr && ! guitar::isAmp (*p));
        openWindow.setVisible (! head && (nam != nullptr || dynamic_cast<te::ExternalPlugin*> (p) != nullptr));
        openWindow.setButtonText (nam != nullptr ? "Importa un .nam" : "Apri la sua finestra");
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

        const bool on = plugin->isEnabled();
        power.setToggleState (on, juce::dontSendNotification);
        headPower.setToggleState (on, juce::dontSendNotification);

        // Spento: manopole sbiadite come quelle degli effetti esclusi, ma ancora da regolare
        for (auto& c : controls)
            c->setAlpha (on ? 1.0f : 0.55f);

        if (const auto summary = guitar::getModuleSummary (*plugin) + (nam != nullptr ? nam->getProblem() : juce::String())
                                       + juce::String (guitar::getSource (*plugin).model.id);
            on != shownOn || summary != shownSummary)
        {
            shownOn = on;
            shownSummary = summary;
            updateTone();
            repaint();
        }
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
        {
            juce::PopupMenu m;
            view.addAmpItems (m, plugin);
            m.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
        }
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
        r.reduce (12, 12);
        screen = {};

        if (picture != nullptr)
        {
            // La cassa sta di fianco, a tutta altezza
            picture->setBounds (r.removeFromLeft (juce::jlimit (150, 306, r.getWidth() * 4 / 10)));
            r.removeFromLeft (14);
        }

        // Le manopole stanno in basso, su tutte le righe che servono; sopra il disegno
        std::vector<ParameterControl*> shown;

        for (size_t i = 0; i < controls.size(); ++i)
        {
            const bool visible = visualiser == nullptr || controlParams[i] == nullptr || visualiser->showsControl (*controlParams[i]);
            controls[i]->setVisible (visible);

            if (visible)
                shown.push_back (controls[i].get());
        }

        const int count = (int) shown.size();
        const bool named = nam != nullptr && tonePanel == nullptr;
        const int cellWidth = juce::jlimit (66, 104, r.getWidth() / juce::jmax (1, juce::jmin (count, 8)));
        const int perRow = juce::jmax (1, r.getWidth() / cellWidth);
        const int numRows = (count + perRow - 1) / perRow;

        // Il disegno resta se gli avanza un'altezza che si legge, altrimenti lo spazio e' delle manopole
        const bool hasPicture = tonePanel != nullptr || named || (visualiser != nullptr && r.getHeight() - 64 * numRows > 70);
        const int maxRow = juce::jmin (112, (hasPicture ? r.getHeight() * 6 / 10 : r.getHeight()) / juce::jmax (1, numRows));
        const int rowHeight = juce::jmax (64, maxRow);
        auto knobs = hasPicture ? r.removeFromBottom (juce::jmin (r.getHeight(), rowHeight * numRows)) : r;
        r.removeFromBottom (10);

        for (int row = 0; row < numRows; ++row)
        {
            const int inRow = juce::jmin (perRow, count - row * perRow);
            auto line = knobs.removeFromTop (rowHeight).withSizeKeepingCentre (inRow * cellWidth, rowHeight);

            for (int i = 0; i < inRow; ++i)
                shown[(size_t) (row * perRow + i)]->setBounds (line.removeFromLeft (cellWidth).reduced (6, 2));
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
            visualiser->setVisible (room && hasPicture);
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

        auto p = plateArea.reduced (12, 0);
        headPower.setBounds (p.removeFromLeft (32).withSizeKeepingCentre (32, juce::jmin (88, p.getHeight() - 8)));
        p.removeFromLeft (8);

        for (int i = 0, n = (int) controls.size(); i < n; ++i)
            controls[(size_t) i]->setBounds (p.getX() + p.getWidth() * i / n, p.getY() + 5, p.getWidth() / n, p.getHeight() - 9);
    }

    void paintHead (juce::Graphics& g)
    {
        gear::covering (g, headArea.toFloat());
        gear::cloth (g, screen.toFloat(), 9.0f, false);

        // Il pannello dei comandi, dello stesso colore, sotto un filo
        g.setColour (colours::outline.withAlpha (0.6f));
        g.fillRect (plateArea.toFloat().withHeight (1.0f));

        // Il frontale resta vuoto: ci scrive solo un modello che manca o che non suona
        if (nam == nullptr || (nam->hasModel() && nam->getProblem().isEmpty()))
            return;

        const auto problem = nam->getProblem();
        g.setColour (problem.isNotEmpty() ? theme::readable (colours::warning) : colours::textMid);
        g.setFont (fonts::ui (13.0f));
        g.drawFittedText (problem.isNotEmpty() ? "Non suona: " + problem : juce::String ("Importa un file .nam, o scegline uno da Ampli"),
                          screen.reduced (20, 8), juce::Justification::centred, 2);
    }

    void paintModelName (juce::Graphics& g, juce::Rectangle<float> r) const
    {
        if (r.getHeight() < 40.0f)
            return;

        surface::display (g, r, 8.0f);
        const auto problem = nam->getProblem();
        const auto name = guitar::getModuleSummary (*plugin);
        auto lines = r.reduced (16.0f, 8.0f).withSizeKeepingCentre (r.getWidth() - 32.0f, 52.0f);
        dots::text (g, dots::fit (name, 3.0f, lines.getWidth()), lines.removeFromTop (30.0f), 3.0f, colours::displayWarm, juce::Justification::centred, juce::Colour());
        g.setColour (problem.isNotEmpty() ? theme::lit (colours::warning) : colours::displayDim);
        g.setFont (fonts::ui (12.0f));
        g.drawText (problem.isNotEmpty() ? "Non suona: " + problem : nam->hasModel() ? nam->getAbout() : juce::String ("Importa un file .nam, o scegline uno da Effetti"),
                    lines, juce::Justification::centred, true);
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
        power.setActiveColour (gear::amber);
        power.setLed (true);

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

        const auto add = [&] (std::unique_ptr<ParameterControl> c, te::AutomatableParameter::Ptr p)
        {
            c->setLarge (true);
            controlParams.push_back (p);
            addAndMakeVisible (*c);
            controls.push_back (std::move (c));
        };
        const auto addControl = [&] (te::AutomatableParameter::Ptr p) { add (std::make_unique<ParameterControl> (p, te::RackType::Ptr()), p); };

        if (amp != nullptr)
            for (auto p : { &amp->gain, &amp->bass, &amp->mid, &amp->treble, &amp->presence, &amp->master })
                addControl (p);

        if (nam != nullptr)
            for (auto p : { &nam->input, &nam->bass, &nam->mid, &nam->treble, &nam->level, &nam->normalise })
                addControl (p);

        const auto paint = [&]
        {
            const auto knobColours = gear::coloursFor (*plugin, controlParams);

            for (size_t i = 0; i < controls.size(); ++i)
                controls[i]->setColour (knobColours[i]);
        };

        if (isHead())
        {
            paint();
            return addPicture();
        }

        if (nam != nullptr)
            return paint();

        if (auto cab = dynamic_cast<devices::CabinetDevice*> (plugin.get()))
        {
            picture = std::make_unique<CabinetPicture> (*cab);
            picture->onImport = [this] { view.importCabinet(); };
            addAndMakeVisible (*picture);
        }

        if (tonePanel == nullptr)
            visualiser = DeviceVisualiser::create (*plugin, colour);

        if (visualiser != nullptr)
        {
            visualiser->onControlsChanged = [this] { resized(); };
            addAndMakeVisible (*visualiser);
        }

        // Un plugin esterno puo' averne centinaia: i primi, il resto nella sua finestra
        for (auto p : plugin->getAutomatableParameters())
            if ((int) controls.size() < 16 && (picture == nullptr || p != &dynamic_cast<devices::CabinetDevice&> (*plugin).model))
                addControl (p);     // il tipo di cassa si sceglie gia' con Cambia

        for (auto& v : gear::plainValuesOf (*plugin))
            add (std::make_unique<ParameterControl> (v), nullptr);

        paint();
    }

    GuitarView& view;
    te::Plugin::Ptr plugin;
    devices::AmpDevice* amp = nullptr;
    devices::NamDevice* nam = nullptr;
    IconButton power { "Accendi o spegni il modulo", icons::power() }, remove { "Togli il modulo dalla catena", icons::close() };
    HeadPower headPower;
    FlatButton openWindow { "Apri la sua finestra", 12.0f }, back { "Ampli", 12.0f };
    std::vector<std::unique_ptr<ParameterControl>> controls;
    std::vector<te::AutomatableParameter::Ptr> controlParams;       ///< uno per controllo
    std::unique_ptr<DeviceVisualiser> visualiser;
    std::unique_ptr<CabinetPicture> picture;
    devices::CabinetDevice* pictured = nullptr;         ///< solo per confronto: potrebbe non esserci piu'
    std::unique_ptr<TonePanel> tonePanel;
    juce::Rectangle<int> titleArea, screen, headArea, plateArea;
    juce::String shownSummary;
    bool shownOn = true;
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

    void resized() override
    {
        viewport.setBounds (getLocalBounds());
        const int n = cards.size(), available = viewport.getWidth() - 2 * margin;
        int wanted = addWidth;

        for (auto* c : cards)
            wanted += c->getWantedWidth();

        // Le schede riempiono la riga; se non ci stanno si stringono un poco, poi si scorre
        const float scale = juce::jlimit (0.84f, 1.25f, (float) (available - n * minLink) / (float) juce::jmax (1, wanted));
        const int content = juce::roundToInt ((float) wanted * scale);
        const int link = juce::jlimit (minLink, 40, (available - content) / juce::jmax (1, n));
        const int total = content + n * link + 2 * margin;
        const bool scrolls = total > viewport.getWidth();
        row.setSize (juce::jmax (viewport.getWidth(), total), getHeight() - (scrolls ? 8 : 0));

        const int height = row.getHeight() - (scrolls ? 2 : 0);
        int x = juce::jmax (margin, (row.getWidth() - total) / 2 + margin);

        for (auto* c : cards)
        {
            const int w = juce::roundToInt ((float) c->getWantedWidth() * scale);
            const juce::Rectangle<int> area (x, 0, w, height);

            if (c != dragging)
                c->setBounds (area);
            else
                c->setTopLeftPosition (c->getX(), area.getY());

            x += w + link;
        }

        addButton.setBounds (x, 0, juce::roundToInt ((float) addWidth * scale), height);
        row.repaint();
    }

private:
    static constexpr int margin = 12, minLink = 15, addWidth = 56, partWidth = 74;

    /** Sotto le schede: il percorso del segnale, dall'ingresso all'uscita. */
    struct Row final : public juce::Component
    {
        ChainStrip* strip = nullptr;

        void paint (juce::Graphics& g) override
        {
            // Lo spinotto d'ingresso, quelli tra una scheda e l'altra e quello d'uscita
            float x = 0.0f;

            for (auto* c : strip->cards)
            {
                gear::jack (g, x, (float) c->getX() + 1.5f, (float) c->getBounds().getCentreY());
                x = (float) c->getRight() - 1.5f;
            }

            gear::jack (g, x, (float) strip->addButton.getX(), (float) strip->addButton.getBounds().getCentreY());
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
                       public juce::SettableTooltipClient,
                       public midiui::ZoneProvider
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
            setTooltip (effect.about + ". Clic per tutti i controlli, clic sull'interruttore per accenderlo o escluderlo, trascina per cambiare l'ordine");

            isModel = dynamic_cast<devices::NamDevice*> (p) != nullptr;

            for (auto& control : effect.controls)
            {
                auto c = gear::makeControl (control);
                c->setTitle (control.name);
                c->setNameOnly (true);
                c->setFader (effect.faders);
                addAndMakeVisible (*c);
                controls.push_back (std::move (c));
            }

            updateState();
        }

        bool isPart() const             { return part; }

        /** La spia nelle schede strette, l'interruttore a pedale nelle altre. */
        std::vector<midiui::Zone> getMidiZones() override
        {
            const auto led = juce::Rectangle<float> (24.0f, 24.0f).withCentre (ledCentre()).toNearestInt();
            return { { part ? led : footswitch, midimap::targets::power (*plugin) } };
        }

        int getWantedWidth() const
        {
            if (part)
                return partWidth;

            const int n = (int) controls.size();
            return effect.faders ? 146 : n > 2 ? 158 : n > 1 || hasDisplay() ? 128 : 104;
        }

        /** Falso se il modello caricato e' passato da effetto ad ampli o viceversa. */
        bool isUpToDate() const         { return part == isRigPart (*plugin) && modelKey == key(); }

        void refresh()
        {
            const auto now = guitar::getModuleSummary (*plugin) + (plugin->isEnabled() ? "+" : "-") + readout();

            if (std::exchange (shown, now) != now)
                updateState();

            // Il mouse puo' uscire passando da una manopola, senza che la scheda lo sappia
            if (const bool over = isMouseOver (true); std::exchange (hovered, over) != over)
                repaint();

            for (auto& c : controls)
                c->refresh();
        }

        void paint (juce::Graphics& g) override
        {
            const bool on = plugin->isEnabled();
            const auto area = getLocalBounds().toFloat();
            surface::panel (g, area, cardRadius);

            if (strip.selected == plugin)
                surface::ring (g, area.withTrimmedBottom (4.0f).reduced (1.5f, 0.0f), cardRadius, gear::amber, 2.0f);
            else if (hovered || strip.dragging == this)
            {
                g.setColour (colours::textDim);
                g.drawRoundedRectangle (area.withTrimmedBottom (4.0f).reduced (2.0f, 0.5f), cardRadius, 1.0f);
            }

            surface::led (g, ledCentre(), 11.0f, gear::amber, on);
            part ? paintPart (g, on) : paintEffect (g, on);
        }

        void resized() override
        {
            if (part)
                return;

            // Dall'alto: spia, menu e nome; il display se c'e'; i comandi; l'interruttore a pedale.
            // Nella scheda bassa tutto si stringe e la spia dell'interruttore lascia il posto
            auto r = getLocalBounds().withTrimmedBottom (4).reduced (9, 0);
            const bool low = r.getHeight() < 180;
            header = r.removeFromTop (headerHeight);
            nameArea = r.removeFromTop (low ? 19 : 30).withTrimmedTop (low ? 3 : 5);
            menuArea = header.withLeft (header.getRight() - 22);
            const int pedal = low ? 26 : 38;
            auto foot = r.removeFromBottom (low ? 34 : 62);
            footswitch = foot.removeFromBottom (pedal + (low ? 5 : 11)).withSizeKeepingCentre (pedal, pedal);
            footLed = low ? juce::Rectangle<int>() : foot.withSizeKeepingCentre (10, 10);
            r.removeFromTop (2);

            display = {};

            if (hasDisplay())
            {
                display = r.removeFromTop (hasImage() ? r.getHeight() * 45 / 100 : 24);
                display = display.withSizeKeepingCentre (juce::jmin (display.getWidth(), hasImage() ? 170 : 124), display.getHeight());
                r.removeFromTop (4);
            }

            const int n = (int) controls.size();
            const int cell = juce::jmin (effect.faders ? 40 : 78, r.getWidth() / juce::jmax (1, n));
            r = r.withSizeKeepingCentre (cell * n, juce::jmin (r.getHeight(), effect.faders ? 130 : juce::jmin (cell, 72) + 14));

            for (auto& c : controls)
                c->setBounds (r.removeFromLeft (cell));
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            setMouseCursor (isSwitch (e.position) || menuArea.contains (e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }

        void mouseEnter (const juce::MouseEvent&) override      { repaint(); }
        void mouseExit (const juce::MouseEvent&) override       { repaint(); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            pressed = false;

            if (e.mods.isPopupMenu() || (! part && menuArea.contains (e.getPosition())))
                return showMenu();

            if (isSwitch (e.position))
            {
                stepped = ! part;
                return toggle();
            }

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
            if (std::exchange (stepped, false))
                repaint();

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

        /** Il valore da leggere sul display, se l'effetto ne ha uno. */
        juce::String readout() const    { return effect.readout != nullptr ? effect.readout->getCurrentValueAsStringWithLabel() : juce::String(); }

        /** Un valore, l'immagine di un pedale o il nome del modello: le curve stanno nel pannello sopra. */
        bool hasDisplay() const         { return effect.readout != nullptr || hasImage() || isModel; }

        /** Escluso: tutto sbiadito, ma ancora da leggere e da regolare. */
        void updateState()
        {
            const bool on = plugin->isEnabled();

            for (size_t i = 0; i < controls.size(); ++i)
            {
                controls[i]->setColour (effect.controls[i].colour);
                controls[i]->setAlpha (on ? 1.0f : 0.55f);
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

        bool isSwitch (juce::Point<float> p) const
        {
            return juce::Rectangle<float> (30.0f, 28.0f).withCentre (ledCentre()).contains (p) || (! part && footswitch.expanded (4).toFloat().contains (p));
        }

        juce::Point<float> ledCentre() const        { return { part ? (float) getWidth() * 0.5f : 16.0f, (float) headerHeight * 0.5f }; }

        void paintPart (juce::Graphics& g, bool on)
        {
            const bool isCabinet = dynamic_cast<devices::CabinetDevice*> (plugin.get()) != nullptr;
            auto c = getLocalBounds().withTrimmedBottom (4).withSizeKeepingCentre (getWidth() - 8, 74).translated (0, 8);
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

            // Le tre righe del menu
            const auto bars = menuArea.toFloat().withSizeKeepingCentre (14.0f, 9.0f);
            g.setColour (isMouseOver() && menuArea.contains (getMouseXYRelative()) ? colours::text : colours::textDim);

            for (float y : { 0.0f, 3.75f, 7.5f })
                g.fillRect (bars.getX(), bars.getY() + y, bars.getWidth(), 1.3f);

            g.setColour (on ? colours::text : colours::textMid);
            g.setFont (fonts::ui (footLed.isEmpty() ? 13.0f : 15.0f, fonts::Weight::semibold));
            g.drawFittedText (guitar::getModuleName (*plugin), nameArea, juce::Justification::centred, 1, 0.75f);

            if (! footLed.isEmpty())
                surface::led (g, footLed.toFloat().getCentre(), 10.0f, gear::amber, on);

            gear::footswitch (g, footswitch.toFloat(), stepped);

            if (display.isEmpty())
                return;

            const auto area = display.toFloat();

            if (hasImage())
            {
                // Un pedale di TONE3000 mostra la sua immagine, e il marchio che chiedono
                const auto& source = guitar::getSource (*plugin);
                tones::drawPicture (g, area, 7.0f, source.tone, strip.view.toneImages.get (source.tone.imageUrl, true));
                tones::drawMark (g, area.reduced (3.0f).removeFromBottom ((float) tones::markHeight).withWidth ((float) tones::markWidth));
                return;
            }

            // Il valore, o il nome di un modello caricato da file
            surface::display (g, area, 5.0f);
            dots::text (g, dots::fit (isModel ? guitar::getModuleSummary (*plugin) : readout(), 2.0f, area.getWidth() - 12.0f), area, 2.0f,
                        colours::displayWarm.withMultipliedAlpha (on ? 1.0f : 0.5f), juce::Justification::centred, juce::Colour());
        }

        const bool part;
        const juce::String modelKey;
        gear::Effect effect;
        std::vector<std::unique_ptr<ParameterControl>> controls;
        static constexpr int headerHeight = 27;
        juce::Rectangle<int> header, nameArea, menuArea, display, footswitch, footLed;
        juce::String shown;
        int startX = 0;
        bool pressed = false, stepped = false, hovered = false, isModel = false;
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
      title (std::make_unique<PresetDisplay>()), ampBar (std::make_unique<AmpBar> (*this)), tuner (std::make_unique<TunerStrip>()),
      input (std::make_unique<InputColumn> (*this)), output (std::make_unique<OutputColumn> (*this)),
      panel (std::make_unique<ModulePanel> (*this)), chain (std::make_unique<ChainStrip> (*this)),
      setup (e), recordBar (e), looperBar (*this), looperOptions (*this), compareBar (*this), soundPicker (*this), live (*this)
{
    for (auto* b : { &previousButton, &nextButton, &saveButton, &compactButton, &liveButton })
        b->setDrawsBackground (true);

    midiui::mark (previousButton, midimap::targets::command ("previousPreset"));
    midiui::mark (nextButton, midimap::targets::command ("nextPreset"));
    midiui::mark (liveButton, midimap::targets::command ("live"));
    previousButton.onClick = [this] { stepSound (-1); };
    nextButton.onClick = [this] { stepSound (1); };
    saveButton.onClick = [this] { showSaveMenu(); };
    compactButton.onClick = [this] { showCompactWindow (compact == nullptr); };
    liveButton.onClick = [this] { setLive (true); };
    tuner->onToggleMute = [this] { toggleMute(); };
    title->onClick = [this] { showSoundsMenu(); };
    variants.onChosen = [this] (int i) { chooseVariant (i); };
    variants.onCleared = [this] (int i) { clearVariant (i); };
    recordBar.onCompare = [this] (te::EditItemID di) { compareBar.show (di); showPage (Page::compare); };
    compareBar.canEdit = [this] { return canEdit(); };
    compareBar.onChooseSounds = [this] { soundPicker.show(); };
    soundPicker.onChosen = [this] (const std::vector<guitar::Sound>& s) { compareBar.playThrough (s); };

    browser.onOpenChanged = [this] (bool open) { if (onBrowserCollapsed) onBrowserCollapsed (! open); };
    browser.onPeek = [this] { sidePeek.peek(); };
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
    looperBar.onShowOptions = [this] { if (getLooper (true) != nullptr) looperOptions.show(); };
    pageButtons[0].setIcon (icons::record());
    pageButtons[0].setTooltip ("Registra la chitarra e riascolta le prese");
    pageButtons[1].setIcon (icons::loop());
    pageButtons[1].setTooltip (juce::String::fromUTF8 ("Suona un giro, si ripete, e ci suoni sopra. Si pu\xc3\xb2 cambiare preset: il loop resta com'\xc3\xa8"));

    pageButtons[2].setIcon (icons::swap());
    pageButtons[2].setTooltip (juce::String::fromUTF8 ("Risuona una presa gi\xc3\xa0 registrata con altri suoni, e confrontali"));

    for (int i = 0; i < 3; ++i)
    {
        pageButtons[i].setOnColours (colours::panelLight, colours::text);
        pageButtons[i].onClick = [this, i] { showPage ((Page) i); };
    }

    for (auto c : std::initializer_list<juce::Component*> { &browser, &previousButton, &nextButton, &saveButton, &compactButton, &liveButton, title.get(), ampBar.get(), &variants, tuner.get(),
                                                            input.get(), output.get(), panel.get(), chain.get(), &recordBar, &looperBar, &compareBar, &pageButtons[0], &pageButtons[1], &pageButtons[2] })
        addAndMakeVisible (c);

    addChildComponent (toneList);
    browser.toFront (false);
    addChildComponent (setup);
    addChildComponent (toneWelcome);
    addChildComponent (looperOptions);
    addChildComponent (soundPicker);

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
    looperBar.refresh();
    compareBar.refresh();

    if (looperOptions.isVisible())
        looperOptions.refresh();

    if (auto l = getLooper())
        if (const auto s = l->takeProblem(); s.isNotEmpty())
        {
            notice (s);
            problem (s);
        }

    input->refresh();
    output->refresh();
    chain->refresh();
    panel->refresh();

    if (ampBar->refresh (track))
        resized();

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
    looperBar.trackChanged();
    looperOptions.setVisible (false);
    compareBar.trackChanged();
    soundPicker.setVisible (false);
    variants.refresh (track);
    ampBar->refresh (track);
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

    for (auto c : std::initializer_list<juce::Component*> { &previousButton, title.get(), &nextButton, &saveButton, ampBar.get(), &variants,
                                                            &compactButton, &liveButton, tuner.get(), &browser })
        c->setVisible (ready);

    for (auto c : std::initializer_list<juce::Component*> { input.get(), output.get(), panel.get(), chain.get(), &pageButtons[0], &pageButtons[1], &pageButtons[2] })
        c->setVisible (ready && ! showingTones);

    recordBar.setVisible (ready && ! showingTones && page == Page::record);
    looperBar.setVisible (ready && ! showingTones && page == Page::looper);
    compareBar.setVisible (ready && ! showingTones && page == Page::compare);

    for (int i = 0; i < 3; ++i)
        pageButtons[i].setToggleState (i == (int) page, juce::dontSendNotification);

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

void GuitarView::showPage (Page newPage)
{
    page = newPage;

    // Si mette adesso, cosi' il primo giro parte senza aspettare niente
    if (page == Page::looper)
        getLooper (true);

    updateVisibility();
    looperBar.refresh();
    compareBar.refresh();
    repaint();
}

void GuitarView::playComparison()       { compareBar.replay(); }
void GuitarView::stepVersion()          { compareBar.step(); }

devices::LooperDevice* GuitarView::getLooper (bool create)
{
    if (track == nullptr || settingUp)
        return nullptr;

    if (auto l = guitar::findLooper (*track); l != nullptr || ! create)
        return l;

    edit->getUndoManager().beginNewTransaction ("Looper");
    return guitar::ensureLooper (*track);
}

bool GuitarView::canLoop()
{
    if (track == nullptr || settingUp || ! canEdit())
        return false;

    // Il looper registra quello che si sente: con l'ascolto spento registrerebbe silenzio
    const auto state = getLooper (true) != nullptr ? getLooper()->getStatus().state : devices::LooperDevice::State::empty;

    if ((state == devices::LooperDevice::State::empty || state == devices::LooperDevice::State::playing) && ! guitar::isHeard (*track))
    {
        notice (guitar::getInputDevice (*track) == nullptr ? "Per il looper serve un ingresso audio" : "Accendi Ascolto: il looper registra quello che senti");
        return false;
    }

    return getLooper() != nullptr;
}

void GuitarView::pressLooper()
{
    if (canLoop())
        if (const auto r = getLooper()->press(); r.failed())
            notice (r.getErrorMessage());
}

void GuitarView::pedalLooper (bool down)
{
    if (down ? canLoop() : getLooper() != nullptr)
        if (const auto r = getLooper()->pedal (down); r.failed())
            notice (r.getErrorMessage());
}

void GuitarView::saveLoop (capture::Destination dest)
{
    if (! canEdit())
        return;

    te::Clip* clip = nullptr;

    if (const auto r = guitar::saveLoop (*track, dest, &clip); r.failed())
        notice (r.getErrorMessage());
    else
        notice ("Loop salvato sulla traccia " + clip->getTrack()->getName() + (dest == capture::Destination::session ? ", nella Session" : ", nell'Arrangement"));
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

    // In una finestra stretta il pulsante della cartella lascia il posto al nome: si salva da qui
    m.addSeparator();
    addSaveItems (m);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (title.get()));
}

void GuitarView::showSaveMenu()
{
    if (track == nullptr)
        return;

    juce::PopupMenu m;
    addSaveItems (m);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (saveButton));
}

juce::String GuitarView::getModelInfo (te::Plugin::Ptr p) const
{
    auto nam = dynamic_cast<devices::NamDevice*> (p.get());
    return nam != nullptr && nam->hasModel() ? nam->getAbout() : juce::String();
}

void GuitarView::addAmpItems (juce::PopupMenu& m, te::Plugin::Ptr amp)
{
    // Di un modello catturato, chi l'ha fatto e da che ampli
    if (const auto info = getModelInfo (amp); info.isNotEmpty())
        m.addSectionHeader (info);

    m.addItem (amp->isEnabled() ? "Spegni l'ampli" : "Accendi l'ampli", [this, amp]
    {
        if (! canEdit())
            return;

        amp->edit.getUndoManager().beginNewTransaction ("Accendi o spegni " + guitar::getModuleName (*amp));
        amp->setEnabled (! amp->isEnabled());
    });
    m.addItem ("Importa un modello NAM...", [this] { importModels(); });
    m.addSeparator();
    m.addItem ("Togli dalla catena", [this, amp] { removeModule (amp); });
}

void GuitarView::addSaveItems (juce::PopupMenu& m)
{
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
    m.addItem ("Pedali NAM...", [this] { sidePeek.peek(); browser.showPedals(); });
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

    if (! pageButtons[0].isVisible())
        return;

    surface::panel (g, dockArea.toFloat(), 12.0f);
    surface::well (g, pagesArea.toFloat(), 8.0f);

    // Mentre registra lo dice tutto il pannello, non solo il pulsante
    if (recordBar.isRecording())
        surface::ring (g, dockArea.toFloat().withTrimmedBottom (4.0f).reduced (1.5f, 0.5f), 12.0f, theme::fill (colours::record), 2.0f);
}

void GuitarView::resized()
{
    auto r = getLocalBounds();
    setup.setBounds (r);
    looperOptions.setBounds (r);
    soundPicker.setBounds (r);

    // Aperto al passaggio del mouse sta sopra al resto, che non si sposta
    const auto column = r.removeFromLeft (sidePeek.isCollapsed() ? SidePeek::stripWidth : metrics::browserWidth);
    browser.setBounds (sidePeek.getState() == SidePanel::strip ? column : column.withWidth (metrics::browserWidth));
    toneWelcome.setBounds (r);

    r.reduce (13, 11);
    auto header = r.removeFromTop (headerHeight);
    const bool tight = header.getWidth() < 960;
    const int side = tight ? 32 : 36, space = tight ? 8 : 12;
    const auto square = [side] (juce::Rectangle<int> a) { return a.withSizeKeepingCentre (side, 36); };
    liveButton.setBounds (square (header.removeFromRight (side)));
    header.removeFromRight (6);
    compactButton.setBounds (square (header.removeFromRight (side)));
    header.removeFromRight (space);

    // Il preset, l'ampli, le varianti e l'accordatore. Dove non ci stanno interi si stringono i canali
    // dell'ampli (un elenco), poi la cartella: si salva anche dal menu del preset
    const int width = header.getWidth();
    const bool roomy = width >= 1060, folder = ! tight;
    previousButton.setBounds (square (header.removeFromLeft (side)));
    header.removeFromLeft (6);

    const int ampWidth = ampBar->widthFor (roomy), variantsWidth = tight || (roomy && width < 1160) ? 138 : 200;
    const int fixed = 6 + side + (folder ? 6 + side : 0) + (ampWidth > 0 ? space + ampWidth : 0) + space + variantsWidth + space;
    const int free = header.getWidth() - fixed;
    const int tunerWidth = juce::jlimit (180, 420, tight ? free - 228 : free / 2);
    title->setBounds (header.removeFromLeft (juce::jmin (360, free - tunerWidth)).reduced (0, 1));
    header.removeFromLeft (6);
    nextButton.setBounds (square (header.removeFromLeft (side)));
    header.removeFromLeft (folder ? 6 : space);
    saveButton.setBounds (folder ? square (header.removeFromLeft (side)) : juce::Rectangle<int>());
    header.removeFromLeft (folder ? space : 0);
    ampBar->setBounds (header.removeFromLeft (ampWidth).reduced (0, 2));
    header.removeFromLeft (ampWidth > 0 ? space : 0);
    tuner->setBounds (header.removeFromRight (tunerWidth).reduced (0, 1));
    header.removeFromRight (space);
    variants.setBounds (header.removeFromLeft (variantsWidth).reduced (0, 2));

    r.removeFromTop (gap);
    toneList.setBounds (r);

    // Nelle finestre basse si stringono barra e catena, mai la testata sotto il leggibile
    dockArea = r.removeFromBottom (juce::jlimit (108, recordHeight, r.getHeight() / 5));
    auto dock = dockArea.withTrimmedBottom (2).reduced (12, 9);
    pagesArea = dock.removeFromLeft (106);
    dock.removeFromLeft (14);
    recordBar.setBounds (dock);
    looperBar.setBounds (dock);
    compareBar.setBounds (dock);
    auto tabs = pagesArea.reduced (3);

    for (int i = 0; i < 3; ++i)
        pageButtons[i].setBounds (tabs.removeFromTop (tabs.getHeight() / (3 - i)).withTrimmedBottom (i < 2 ? 2 : 0));

    r.removeFromBottom (gap);
    chain->setBounds (r.removeFromBottom (juce::jlimit (168, boardHeight, r.getHeight() * 42 / 100)));
    r.removeFromBottom (gap);
    input->setBounds (r.removeFromLeft (sideWidth));
    r.removeFromLeft (gap);
    output->setBounds (r.removeFromRight (sideWidth));
    r.removeFromRight (gap);
    panel->setBounds (r);
}

} // namespace sonora
