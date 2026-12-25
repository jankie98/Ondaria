/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarView.h"
#include "DeviceVisualiser.h"
#include "FreezeUI.h"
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
    constexpr int gap = 12, columnWidth = 132, chainHeight = 132, recordHeight = 110, headerHeight = 44;

    void drawCard (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour c)
    {
        g.setColour (c);
        g.fillRoundedRectangle (r.toFloat(), cardRadius);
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
            g.setColour (over || down ? colours::hover : colours::panelLight);
            g.fillRoundedRectangle (r.toFloat(), 8.0f);
            r.reduce (10, 0);
            icons::draw (g, icons::chevron (0), r.removeFromRight (11).withSizeKeepingCentre (11, 11).toFloat(), colours::textDim);
            g.setColour (colours::text);
            g.setFont (fonts::ui (12.0f));
            g.drawText (getButtonText(), r.withTrimmedRight (6), juce::Justification::centredLeft, true);
        }
    };

    /** I segni accanto a un meter, con la stessa scala (da -60 a +6 dB). */
    void drawMeterScale (juce::Graphics& g, juce::Rectangle<int> meter, int x)
    {
        g.setFont (fonts::mono (10.5f));
        g.setColour (colours::textDim);

        for (int db : { 0, -12, -24, -48 })
        {
            const float y = (float) meter.getBottom() - (float) meter.getHeight() * ((float) db + 60.0f) / 66.0f;
            g.drawText (juce::String (db), juce::Rectangle<float> ((float) x, y - 6.0f, 26.0f, 12.0f), juce::Justification::centredLeft);
        }
    }

    juce::String originOf (te::Plugin& p)
    {
        if (auto external = dynamic_cast<te::ExternalPlugin*> (&p))
            return external->desc.pluginFormatName;

        return dynamic_cast<devices::Device*> (&p) != nullptr ? "Ondaria" : "Integrato";
    }

    te::Plugin::Array modulesOf (te::AudioTrack* t)
    {
        return t != nullptr ? guitar::getModules (*t) : te::Plugin::Array();
    }
}

//==============================================================================
/** Nome del suono in uso; un clic apre l'elenco. */
class GuitarView::SoundTitle final : public juce::Button
{
public:
    SoundTitle() : juce::Button ("Suono") { setTooltip ("Il suono in uso. Clic per sceglierne un altro"); }

    void set (const juce::String& newName, bool newModified)
    {
        if (name == newName && modified == newModified)
            return;

        name = newName;
        modified = newModified;
        repaint();
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds();
        g.setColour (over ? colours::panelLight : colours::panel);
        g.fillRoundedRectangle (r.toFloat(), 10.0f);
        r.reduce (14, 0);
        icons::draw (g, icons::chevron (0), r.removeFromRight (12).withSizeKeepingCentre (12, 12).toFloat(), colours::textMid);
        r.removeFromRight (8);

        const auto font = fonts::ui (16.0f, fonts::Weight::semibold), small = fonts::ui (11.0f);
        const auto shown = name.isEmpty() ? juce::String ("Senza nome") : name;
        const int extra = modified ? (int) textWidth (small, "modificato") + 12 : 0;
        const int w = juce::jmin (r.getWidth() - extra, (int) textWidth (font, shown) + 4);
        g.setFont (font);
        g.setColour (colours::text);
        g.drawText (shown, r.removeFromLeft (w), juce::Justification::centredLeft, true);

        if (modified)
        {
            g.setFont (small);
            g.setColour (colours::warning);
            g.drawText ("modificato", r.withTrimmedLeft (8), juce::Justification::centredLeft);
        }
    }

private:
    juce::String name;
    bool modified = false;
};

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

        for (auto c : std::initializer_list<juce::Component*> { &chooser, &meter, &trim })
            addAndMakeVisible (c);
    }

    ~InputColumn() override     { connect (nullptr); }

    void refresh()
    {
        auto d = device();

        if (d != connected)
            connect (d);

        chooser.setButtonText (view.track == nullptr ? juce::String() : d != nullptr ? recording::getInputName (*view.track) : juce::String ("Scegli..."));
        trim.setEnabled (d != nullptr);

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
        drawCard (g, getLocalBounds(), colours::panel);
        g.setColour (colours::text);
        g.setFont (fonts::ui (13.0f, fonts::Weight::semibold));
        g.drawText ("Ingresso", titleArea, juce::Justification::centredLeft);
        drawMeterScale (g, meter.getBounds(), meter.getRight() + 8);

        const auto [text, colour] = [this]() -> std::pair<juce::String, juce::Colour>
        {
            switch (advice)
            {
                case Advice::noInput:   return { "Nessun ingresso", colours::warning };
                case Advice::silent:    return { "Suona qualcosa", colours::textDim };
                case Advice::low:       return { "Basso: alza il trim", colours::warning };
                case Advice::good:      return { "Livello giusto", colours::play };
                case Advice::high:      return { "Un po' alto", colours::warning };
                case Advice::clipping:  return { "Troppo alto", colours::record };
            }

            return {};
        }();

        g.setColour (colour);
        g.setFont (fonts::ui (11.0f));
        g.drawText (text, adviceArea, juce::Justification::centred);

        auto label = labelArea;
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (13.0f));
        g.drawText ("Trim", label.removeFromTop (18), juce::Justification::centred);
        g.setFont (fonts::mono (12.0f));
        g.setColour (colours::text);
        const double db = juce::jmap (trim.getValue(), -range, range);
        g.drawText ((db > 0.04 ? "+" : "") + juce::String (std::abs (db) < 0.05 ? 0.0 : db, 1) + " dB", label.removeFromTop (18), juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 14);
        titleArea = r.removeFromTop (18);
        r.removeFromTop (12);
        chooser.setBounds (r.removeFromTop (36));
        r.removeFromTop (12);
        labelArea = r.removeFromBottom (36);
        trim.setBounds (r.removeFromBottom (56).withSizeKeepingCentre (56, 56));
        r.removeFromBottom (6);
        adviceArea = r.removeFromBottom (18).expanded (10, 0);
        r.removeFromBottom (8);
        meter.setBounds (r.withSizeKeepingCentre (14, juce::jmin (r.getHeight(), 260)).translated (-16, 0));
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
        m.addItem ("Rivedi i tre passi...", [this] { view.showSetup (true); });
        m.addItem ("Impostazioni audio...", [this] { if (view.onShowAudioSettings) view.onShowAudioSettings(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (chooser));
    }

    GuitarView& view;
    MenuButton chooser;
    LevelMeter meter;
    KnobSlider trim;
    te::WaveInputDevice* connected = nullptr;
    juce::Rectangle<int> titleArea, adviceArea, labelArea;
    Advice advice = Advice::noInput;
    float highest = -100.0f;
    juce::uint32 highestTime = 0;
    double shownTrim = 0.0;
};

//==============================================================================
/** Ascolto, livello e volume di quello che esce. */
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
                    view.status ("Ascolto acceso. Se senti anche il suono pulito, abbassa l'ascolto diretto sulla scheda");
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
        listen.setToggleState (on, juce::dontSendNotification);

        if (const bool warn = view.track != nullptr && ! on; warn != warning)
        {
            warning = warn;
            resized();
            repaint();
        }

        if (volume != nullptr)
            volume->refresh();

        const auto now = juce::Time::getMillisecondCounter();

        if (const float level = meter.getLevelDb(); level > peak || now - peakTime > 3000)
        {
            peak = level;
            peakTime = now;
            repaint (peakArea);
        }
    }

    void paint (juce::Graphics& g) override
    {
        drawCard (g, getLocalBounds(), colours::panel);
        g.setColour (colours::text);
        g.setFont (fonts::ui (13.0f, fonts::Weight::semibold));
        g.drawText ("Uscita", titleArea, juce::Justification::centredLeft);
        drawMeterScale (g, meter.getBounds(), meter.getRight() + 8);
        g.setFont (fonts::ui (11.0f));

        if (warning)
        {
            g.setColour (colours::warning);
            g.drawFittedText (juce::String::fromUTF8 ("Ascolto \xc3\xa8 spento: ampli ed effetti non si sentono"), warningArea, juce::Justification::centredTop, 4, 1.0f);
        }

        g.setColour (peak > 0.0f ? colours::record : colours::textDim);
        g.drawText (peak <= -60.0f ? juce::String ("Silenzio") : "Picco " + juce::String (peak, 1) + " dB", peakArea, juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 14);
        titleArea = r.removeFromTop (18);
        r.removeFromTop (12);
        listen.setBounds (r.removeFromTop (36));

        if (warning)
        {
            r.removeFromTop (8);
            warningArea = r.removeFromTop (30).expanded (6, 0);
        }

        r.removeFromTop (12);
        auto bottom = r.removeFromBottom (92);

        if (volume != nullptr)
            volume->setBounds (bottom);

        r.removeFromBottom (6);
        peakArea = r.removeFromBottom (18).expanded (10, 0);
        r.removeFromBottom (8);
        meter.setBounds (r.withSizeKeepingCentre (22, juce::jmin (r.getHeight(), 260)).translated (-16, 0));
    }

private:
    class ListenButton final : public juce::Button
    {
    public:
        ListenButton() : juce::Button ("Ascolto") {}

        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            const bool on = getToggleState();
            const auto fill = on ? colours::accent : colours::warning;
            g.setColour (over ? fill.brighter (0.1f) : fill);
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
            const auto ink = theme::textOn (fill);
            g.setFont (fonts::ui (12.0f, fonts::Weight::medium));

            if (! on)
            {
                g.setColour (ink);
                g.drawText ("Accendi Ascolto", getLocalBounds(), juce::Justification::centred);
                return;
            }

            auto r = getLocalBounds().withSizeKeepingCentre (72, getHeight());
            icons::draw (g, icons::headphones(), r.removeFromLeft (15).withSizeKeepingCentre (15, 15).toFloat(), ink);
            g.setColour (ink);
            g.drawText ("Ascolto", r.withTrimmedLeft (8), juce::Justification::centredLeft);
        }
    };

    GuitarView& view;
    ListenButton listen;
    LevelMeter meter;
    std::unique_ptr<ParameterControl> volume;
    juce::Rectangle<int> titleArea, peakArea, warningArea;
    bool warning = false;
    float peak = -100.0f;
    juce::uint32 peakTime = 0;
};

//==============================================================================
/** Il cono di una cassa con il microfono davanti, da trascinare tra centro e bordo. */
class CabinetPicture final : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    CabinetPicture (devices::CabinetDevice& c, juce::Colour col) : cabinet (c), keepAlive (&c), colour (col)
    {
        setTooltip ("Trascina il microfono: al centro del cono il suono brilla, sul bordo si scurisce");
    }

    ~CabinetPicture() override      { endGesture(); }

    std::function<void()> onOpen;       ///< clic fuori dal cono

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
        g.setColour (colours::outline);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f, 1.0f);
        g.setOpacity (cabinet.isEnabled() ? 1.0f : 0.45f);

        const auto box = boxArea();
        const auto cone = coneArea();
        const float a = cabinet.isEnabled() ? 1.0f : 0.45f;
        g.setColour (colours::panel.withMultipliedAlpha (a));
        g.fillRoundedRectangle (box, 10.0f);
        g.setColour (colours::outline.withMultipliedAlpha (a));
        g.drawRoundedRectangle (box, 10.0f, 1.0f);
        g.setColour (colours::panelLight.withMultipliedAlpha (a));
        g.fillEllipse (cone);
        g.setColour (colours::outline.brighter (0.1f).withMultipliedAlpha (a));

        for (float size : { 1.0f, 0.8f, 0.62f, 0.34f })
            g.drawEllipse (cone.withSizeKeepingCentre (cone.getWidth() * size, cone.getHeight() * size), size > 0.9f ? 2.0f : 1.0f);

        const auto mic = micPosition();
        g.setColour (colour.withAlpha (0.5f * a));
        const float dashes[] = { 3.0f, 3.0f };
        g.drawDashedLine ({ cone.getCentre(), { cone.getRight(), cone.getCentreY() } }, dashes, 2, 1.5f);
        g.setColour (colour.withMultipliedAlpha (a));
        g.fillEllipse (juce::Rectangle<float> (22.0f, 22.0f).withCentre (mic));
        g.setColour (colours::background);
        g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (mic));

        auto text = getLocalBounds().withLeft ((int) box.getRight() + 14).withTrimmedRight (8);

        if (text.getWidth() < 60)
            return;

        text = text.withSizeKeepingCentre (text.getWidth(), juce::jmin (86, text.getHeight()));
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (11.0f));
        g.drawText (cabinet.isEnabled() ? "Cabinet" : "Cabinet spento", text.removeFromTop (18), juce::Justification::centredLeft);
        g.setColour (colours::text);
        g.setFont (fonts::ui (13.0f, fonts::Weight::medium));
        g.drawText (guitar::getModuleSummary (cabinet), text.removeFromTop (20), juce::Justification::centredLeft, true);
        const float m = cabinet.mic.getCurrentValue();
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.0f));
        g.drawFittedText (m < 2.0f ? "Microfono al centro del cono" : m > 8.0f ? "Microfono sul bordo del cono" : juce::String::fromUTF8 ("Microfono a met\xc3\xa0 del cono"),
                          text, juce::Justification::topLeft, 3, 1.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! coneArea().expanded (8.0f).contains (e.position))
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

        const auto cone = coneArea();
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

    juce::Rectangle<float> boxArea() const
    {
        auto r = getLocalBounds().toFloat().reduced (14.0f);
        const float size = juce::jmin (r.getHeight(), r.getWidth() > 260.0f ? r.getWidth() * 0.56f : r.getWidth());
        return r.withWidth (size).withSizeKeepingCentre (size, size);
    }

    juce::Rectangle<float> coneArea() const         { return boxArea().reduced (10.0f); }

    juce::Point<float> micPosition() const
    {
        const auto c = coneArea();
        return c.getCentre().translated (c.getWidth() * travel * cabinet.mic.getCurrentValue() / 10.0f, 0.0f);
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
    juce::Colour colour;
    juce::String shown;
    float before = 0.0f;
    bool dragging = false;
};

//==============================================================================
/** Il modulo scelto, in grande. */
class GuitarView::ModulePanel final : public juce::Component
{
public:
    explicit ModulePanel (GuitarView& v) : view (v)
    {
        power.setActiveColour (colours::warning);
        power.onClick = [this]
        {
            if (plugin == nullptr || ! view.canEdit())
                return;

            plugin->edit.getUndoManager().beginNewTransaction ("Accendi o spegni " + guitar::getModuleName (*plugin));
            plugin->setEnabled (! plugin->isEnabled());
        };

        remove.onClick = [this]
        {
            if (plugin == nullptr || ! view.canEdit())
                return;

            // Il pannello si ricostruisce: si aspetta che il clic sia finito
            juce::MessageManager::callAsync ([p = plugin]
            {
                p->edit.getUndoManager().beginNewTransaction ("Togli " + guitar::getModuleName (*p));
                p->deleteFromParent();
            });
        };

        openWindow.setBaseColour (colours::panelLight);
        openWindow.onClick = [this]
        {
            if (nam != nullptr)
                view.importModels();
            else if (plugin != nullptr)
                plugin->showWindowExplicitly();
        };

        addAndMakeVisible (power);
        addAndMakeVisible (remove);
        addChildComponent (openWindow);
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

        power.setVisible (p != nullptr);
        remove.setVisible (p != nullptr);
        openWindow.setVisible (nam != nullptr || dynamic_cast<te::ExternalPlugin*> (p) != nullptr);
        openWindow.setButtonText (nam != nullptr ? "Importa un .nam" : "Apri la sua finestra");

        if (p != nullptr)
            build();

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
        drawCard (g, getLocalBounds(), colours::panel);

        if (plugin == nullptr)
        {
            g.setColour (colours::textDim);
            g.setFont (fonts::ui (13.0f));
            g.drawText ("Scegli un modulo della catena, o aggiungine uno da Pedali", getLocalBounds(), juce::Justification::centred);
            return;
        }

        g.setColour (colours::background);
        g.fillRoundedRectangle (body.toFloat(), 10.0f);

        auto r = titleArea;
        const auto font = fonts::ui (17.0f, fonts::Weight::semibold);
        const auto name = guitar::getModuleName (*plugin);
        g.setFont (font);
        g.setColour (shownOn ? colours::text : colours::textDim);
        g.drawText (name, r.removeFromLeft (juce::jmin (r.getWidth() - 70, (int) textWidth (font, name) + 6)), juce::Justification::centredLeft, true);
        r.removeFromLeft (8);

        const auto origin = shownOn ? originOf (*plugin) : juce::String ("Spento");
        g.setFont (fonts::ui (11.0f));
        auto badge = r.removeFromLeft ((int) textWidth (fonts::ui (11.0f), origin) + 16).withSizeKeepingCentre ((int) textWidth (fonts::ui (11.0f), origin) + 16, 20);
        g.setColour (colours::panelLight);
        g.fillRoundedRectangle (badge.toFloat(), 5.0f);
        g.setColour (colours::textDim);
        g.drawText (origin, badge, juce::Justification::centred);

        if (! voices.empty())
        {
            g.setColour (colours::panelLight);
            g.fillRoundedRectangle (voicesArea.toFloat(), 9.0f);
        }

        if (hasGrille())
            paintGrille (g);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 16);
        auto header = r.removeFromTop (34);
        remove.setBounds (header.removeFromRight (30).withSizeKeepingCentre (30, 30));
        power.setBounds (header.removeFromRight (30).withSizeKeepingCentre (30, 30));
        header.removeFromRight (8);

        if (! voices.empty())
        {
            voicesArea = header.removeFromRight (264);
            auto v = voicesArea.reduced (3);

            for (auto& b : voices)
                b->setBounds (v.removeFromLeft (86));
        }

        if (openWindow.isVisible())
            openWindow.setBounds (header.removeFromRight (130).reduced (0, 2));

        titleArea = header;
        r.removeFromTop (14);
        body = r;
        r.reduce (14, 14);
        grille = {};

        // Le manopole stanno in basso, su tutte le righe che servono; sopra il disegno
        const int count = (int) controls.size();
        const int cellWidth = juce::jlimit (76, 104, r.getWidth() / juce::jmax (1, juce::jmin (count, 8)));
        const int perRow = juce::jmax (1, r.getWidth() / cellWidth);
        const int numRows = (count + perRow - 1) / perRow;
        const bool hasPicture = visualiser != nullptr || picture != nullptr || tonePanel != nullptr || hasGrille();
        const int maxRow = juce::jmin (118, (hasPicture ? r.getHeight() * 6 / 10 : r.getHeight()) / juce::jmax (1, numRows));
        const int rowHeight = juce::jmax (64, maxRow);
        auto knobs = hasPicture ? r.removeFromBottom (juce::jmin (r.getHeight(), rowHeight * numRows)) : r;
        r.removeFromBottom (12);

        for (int row = 0; row < numRows; ++row)
        {
            const int inRow = juce::jmin (perRow, count - row * perRow);
            auto line = knobs.removeFromTop (rowHeight).withSizeKeepingCentre (inRow * cellWidth, rowHeight);

            for (int i = 0; i < inRow; ++i)
                controls[(size_t) (row * perRow + i)]->setBounds (line.removeFromLeft (cellWidth).reduced (6, 4));
        }

        const bool room = r.getHeight() > 50;

        if (hasGrille() && room)
        {
            if (picture != nullptr)
            {
                auto right = r.removeFromRight (juce::jmin (330, r.getWidth() * 4 / 10));
                r.removeFromRight (14);
                picture->setBounds (right);
            }

            grille = r;
        }
        else if (picture != nullptr && room)
        {
            picture->setBounds (r.removeFromLeft (juce::jmin (330, r.getWidth() * 4 / 10)));
            r.removeFromLeft (14);
        }

        if (picture != nullptr)
            picture->setVisible (room);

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
    bool hasGrille() const      { return (amp != nullptr || nam != nullptr) && tonePanel == nullptr; }

    void updateTone()
    {
        if (tonePanel != nullptr)
            tonePanel->setSource (guitar::getSource (*plugin), plugin->isEnabled(), nam != nullptr ? nam->getProblem() : juce::String());
    }

    void build()
    {
        const auto colour = view.track->getColour();
        power.setActiveColour (colour);

        const auto addControl = [&] (te::AutomatableParameter::Ptr p)
        {
            auto c = std::make_unique<ParameterControl> (p, te::RackType::Ptr());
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
                b->setOnColours (colours::outline, colours::text);
                b->onClick = [this, i]
                {
                    amp->edit.getUndoManager().beginNewTransaction ("Voce dell'ampli");
                    const float before = amp->voice.getCurrentExplicitValue();
                    amp->voice.setParameter ((float) i, juce::sendNotification);
                    parameters::recordChange (amp->voice, before);
                };
                addAndMakeVisible (*b);
                voices.push_back (std::move (b));
            }

            for (auto p : { &amp->gain, &amp->bass, &amp->mid, &amp->treble, &amp->presence, &amp->master })
                addControl (p);
        }

        if (nam != nullptr)
            for (auto p : { &nam->input, &nam->bass, &nam->mid, &nam->treble, &nam->level, &nam->normalise })
                addControl (p);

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

            if (nam != nullptr)
                return;
        }

        if (hasGrille())
        {
            if (nam != nullptr && nam->isPedal())
                return;

            // La prima cassa dopo l'ampli
            for (auto p : modulesOf (view.track))
                if (auto cab = dynamic_cast<devices::CabinetDevice*> (p); cab != nullptr && picture == nullptr)
                {
                    picture = std::make_unique<CabinetPicture> (*cab, colour);
                    picture->onOpen = [this, cab]
                    {
                        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer (&view), p = te::Plugin::Ptr (cab)]
                        {
                            if (safe != nullptr)
                                safe->select (p.get());
                        });
                    };
                    addAndMakeVisible (*picture);
                }

            return;
        }

        if (auto cab = dynamic_cast<devices::CabinetDevice*> (plugin.get()))
        {
            picture = std::make_unique<CabinetPicture> (*cab, colour);
            addAndMakeVisible (*picture);
        }

        if (tonePanel == nullptr)
            visualiser = DeviceVisualiser::create (*plugin, colour);

        if (visualiser != nullptr)
            addAndMakeVisible (*visualiser);

        // Un plugin esterno puo' averne centinaia: i primi, il resto nella sua finestra
        for (auto p : plugin->getAutomatableParameters())
            if ((int) controls.size() < 16)
                addControl (p);
    }

    void paintGrille (juce::Graphics& g) const
    {
        if (grille.isEmpty())
            return;

        const auto r = grille.toFloat().reduced (0.5f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (r, 8.0f, 1.0f);

        const auto font = fonts::ui (juce::jmin (28.0f, r.getHeight() * 0.3f), fonts::Weight::semibold);
        const auto name = guitar::getModuleSummary (*plugin);
        const auto problem = nam != nullptr ? nam->getProblem() : juce::String();
        const auto detail = nam == nullptr ? juce::String() : problem.isNotEmpty() ? "Non suona: " + problem
                              : nam->hasModel() ? nam->getAbout() : juce::String ("Importa un file .nam, o scegline uno da Ampli");
        const auto smallFont = fonts::ui (12.0f);
        const float detailHeight = detail.isEmpty() ? 0.0f : 18.0f;
        const auto label = juce::Rectangle<float> (juce::jmin (r.getWidth() - 20.0f, juce::jmax (textWidth (font, name), textWidth (smallFont, detail)) + 40.0f),
                                                   juce::jmin (r.getHeight() - 8.0f, font.getHeight() + detailHeight + 20.0f)).withCentre (r.getCentre());
        const auto dots = r.reduced (10.0f);
        g.setColour (colours::outline.withAlpha (0.8f));

        for (float y = dots.getY(); y < dots.getBottom(); y += 9.0f)
            for (float x = dots.getX(); x < dots.getRight(); x += 9.0f)
                if (! label.contains (x, y))
                    g.fillRect (x, y, 2.0f, 2.0f);

        g.setColour (shownOn ? view.track->getColour() : colours::textDim);
        g.setFont (font);
        auto lines = label.reduced (12.0f, 0.0f).withSizeKeepingCentre (label.getWidth() - 24.0f, font.getHeight() + detailHeight);
        g.drawFittedText (name, lines.removeFromTop (font.getHeight()).toNearestInt(), juce::Justification::centred, 1, 0.6f);

        if (detail.isNotEmpty())
        {
            g.setColour (problem.isNotEmpty() ? colours::warning : colours::textMid);
            g.setFont (smallFont);
            g.drawText (detail, lines, juce::Justification::centred, true);
        }
    }

    GuitarView& view;
    te::Plugin::Ptr plugin;
    devices::AmpDevice* amp = nullptr;
    devices::NamDevice* nam = nullptr;
    IconButton power { "Accendi o spegni il modulo", icons::power() }, remove { "Togli il modulo dalla catena", icons::close() };
    FlatButton openWindow { "Apri la sua finestra", 12.0f };
    std::vector<std::unique_ptr<FlatButton>> voices;
    std::vector<std::unique_ptr<ParameterControl>> controls;
    std::unique_ptr<DeviceVisualiser> visualiser;
    std::unique_ptr<CabinetPicture> picture;
    std::unique_ptr<TonePanel> tonePanel;
    juce::Rectangle<int> titleArea, body, grille, voicesArea;
    juce::String shownSummary;
    bool shownOn = true;
};

//==============================================================================
/** La catena: una scheda per modulo, da trascinare per cambiare l'ordine. */
class GuitarView::ChainStrip final : public juce::Component
{
public:
    explicit ChainStrip (GuitarView& v) : view (v)
    {
        viewport.setViewedComponent (&row, false);
        viewport.setScrollBarsShown (false, true);
        addAndMakeVisible (viewport);
        row.strip = this;
    }

    /** Rifa' le schede se i moduli sono cambiati; il modulo scelto resta lo stesso, o il piu' vicino. */
    void refresh()
    {
        const auto modules = modulesOf (view.track);
        bool same = modules.size() == cards.size();

        for (int i = 0; same && i < cards.size(); ++i)
            same = cards[i]->plugin.get() == modules[i];

        if (! same && ! dragging)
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
                te::Plugin* next = nullptr;

                // La prima volta l'ampli, che e' il cuore del suono
                if (oldIndex < 0 && view.track != nullptr)
                    next = guitar::getAmp (*view.track);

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

        for (auto* c : cards)
            c->repaint();

        for (auto* c : cards)
            if (c->plugin == selected)
                viewport.setViewPosition (juce::jlimit (juce::jmax (0, c->getRight() - viewport.getWidth()), juce::jmax (0, c->getX()), viewport.getViewPositionX()), 0);
    }

    void paint (juce::Graphics& g) override
    {
        const auto tap = [&g] (juce::Rectangle<int> r, const juce::String& a, const juce::String& b)
        {
            auto box = r.withSizeKeepingCentre (r.getWidth(), 48);
            g.setColour (colours::record);
            g.drawEllipse (box.removeFromTop (12).withSizeKeepingCentre (10, 10).toFloat(), 2.0f);
            g.setColour (colours::text);
            g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
            g.drawText (a, box.removeFromTop (18), juce::Justification::centredBottom);
            g.setColour (colours::textDim);
            g.setFont (fonts::ui (11.0f));
            g.drawText (b, box, juce::Justification::centred);
        };

        tap (getLocalBounds().removeFromLeft (tapWidth), "DI", "pulita");
        tap (getLocalBounds().removeFromRight (tapWidth), "Suono", "finito");
    }

    void resized() override
    {
        viewport.setBounds (getLocalBounds().reduced (tapWidth, 0));
        const int n = juce::jmax (1, cards.size());
        const int w = juce::jlimit (92, 150, (viewport.getWidth() - (n + 1) * link) / n);
        const int total = n * w + (n + 1) * link;
        row.setSize (juce::jmax (viewport.getWidth(), total), getHeight() - (total > viewport.getWidth() ? 10 : 0));
        int x = juce::jmax (link, (row.getWidth() - n * w - (n - 1) * link) / 2);

        for (auto* c : cards)
        {
            if (c != dragging)
                c->setBounds (x, 0, w, row.getHeight());

            x += w + link;
        }
    }

private:
    static constexpr int tapWidth = 44, link = 12;

    /** Lo sfondo delle schede, con la linea che le collega. */
    struct Row final : public juce::Component
    {
        ChainStrip* strip = nullptr;

        void paint (juce::Graphics& g) override
        {
            g.setColour (colours::outline);
            g.fillRect (0, getHeight() / 2 - 1, getWidth(), 2);
        }
    };

    class Card final : public juce::Component,
                       public juce::SettableTooltipClient
    {
    public:
        Card (ChainStrip& s, te::Plugin* p) : strip (s), plugin (p), main (guitar::getMainParameter (*p))
        {
            setTooltip ("Clic per aprirlo, clic sul punto per accenderlo o spegnerlo, trascina per cambiare l'ordine");
        }

        void refresh()
        {
            const auto now = guitar::getModuleSummary (*plugin) + (plugin->isEnabled() ? "+" : "-")
                                + (main != nullptr ? juce::String (main->getCurrentNormalisedValue(), 2) : juce::String());

            if (now != shown)
            {
                shown = now;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            const auto colour = strip.view.track != nullptr ? strip.view.track->getColour() : colours::accent;
            const bool on = plugin->isEnabled(), chosen = strip.selected == plugin;
            auto r = getLocalBounds();
            g.setColour (isMouseOver() || strip.dragging == this ? colours::panelLight : colours::panel);
            g.fillRoundedRectangle (r.toFloat(), 10.0f);

            if (chosen)
            {
                g.setColour (colour);
                g.drawRoundedRectangle (r.toFloat().reduced (0.75f), 10.0f, 1.5f);
            }

            g.setColour (on ? colour : colours::outline.brighter (0.2f));
            g.fillEllipse (powerDot());

            const float alpha = on ? 1.0f : 0.5f;
            auto text = r.removeFromBottom (juce::jmin (56, r.getHeight() / 2));
            g.setColour (colours::text.withMultipliedAlpha (alpha));
            g.setFont (fonts::ui (13.0f, fonts::Weight::medium));
            g.drawText (guitar::getModuleName (*plugin), text.removeFromTop (20).reduced (4, 0), juce::Justification::centred, true);
            g.setColour (colours::textMid.withMultipliedAlpha (alpha));
            g.setFont (fonts::mono (10.5f));
            g.drawText (guitar::getModuleSummary (*plugin), text.removeFromTop (16).reduced (4, 0), juce::Justification::centred, true);

            if (auto& source = guitar::getSource (*plugin); source.isValid())
            {
                r.removeFromTop (juce::jmin (28, r.getHeight() / 3));

                if (r.getHeight() >= 20)
                    tones::drawPicture (g, r.reduced (10, 0).withTrimmedBottom (4).toFloat(), 5.0f, source.tone, strip.view.toneImages.get (source.tone.imageUrl, true));

                // Per ultimi: nelle finestre basse l'immagine arriva fin qui
                tones::drawMark (g, { 9.0f, 9.0f, (float) tones::markWidth, (float) tones::markHeight });
                g.setColour (on ? colour : colours::outline.brighter (0.2f));
                g.fillEllipse (powerDot());

                return;
            }

            if (main == nullptr || r.getHeight() < 40)
                return;

            // Manopola in miniatura: si regola aprendo il modulo
            const auto centre = juce::Point<float> ((float) r.getCentreX(), (float) r.getBottom() - 20.0f);
            constexpr float from = juce::MathConstants<float>::pi * 1.25f, to = juce::MathConstants<float>::pi * 2.75f, radius = 14.0f;
            const juce::PathStrokeType stroke (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
            juce::Path back, value;
            back.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, to, true);
            g.setColour (colours::outline);
            g.strokePath (back, stroke);
            value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, from + (to - from) * main->getCurrentNormalisedValue(), true);
            g.setColour (colour.withMultipliedAlpha (alpha));
            g.strokePath (value, stroke);
        }

        void mouseEnter (const juce::MouseEvent&) override      { repaint(); }
        void mouseExit (const juce::MouseEvent&) override       { repaint(); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (powerDot().expanded (9.0f).contains (e.position))
            {
                if (strip.view.canEdit())
                {
                    plugin->edit.getUndoManager().beginNewTransaction ("Accendi o spegni " + guitar::getModuleName (*plugin));
                    plugin->setEnabled (! plugin->isEnabled());
                    refresh();
                }

                pressed = false;
                return;
            }

            pressed = true;
            startX = getX();
            strip.select (plugin.get());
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

            setTopLeftPosition (startX + e.getDistanceFromDragStartX(), 0);
            strip.moveWhileDragging (*this);
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (strip.dragging == this)
                strip.endDrag (*this);
        }

        ChainStrip& strip;
        te::Plugin::Ptr plugin;

    private:
        juce::Rectangle<float> powerDot() const     { return juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ (float) getWidth() - 19.0f, 18.0f }); }

        te::AutomatableParameter::Ptr main;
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
    juce::OwnedArray<Card> cards;
    Card* dragging = nullptr;
    te::Plugin::Ptr selected;
};

//==============================================================================
GuitarView::GuitarView (te::Engine& e)
    : engine (e), tones (tone3000::Client::getDefaultConfig (e)), toneImages (tones), browser (e), toneList (tones, toneImages),
      previousButton ("Suono precedente", icons::chevron (-1)), nextButton ("Suono successivo", icons::chevron (1)),
      saveButton ("Salva il suono", icons::folder()),
      compactButton ("Finestra compatta: resta sopra alle altre", icons::miniWindow()),
      liveButton (juce::String::fromUTF8 ("Modalit\xc3\xa0 live a schermo intero (F11)"), icons::expand()),
      title (std::make_unique<SoundTitle>()), tuner (std::make_unique<TunerStrip>()),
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

    browser.onSoundChosen = [this] (const guitar::Sound& s) { chooseSound (s); };
    browser.onSoundMenu = [this] (const guitar::Sound& s, juce::Point<int> p) { showSoundMenu (s, p); };
    browser.onAddModule = [this] (const juce::String& type) { addModule (type); };
    browser.onImportCabinet = [this] { importCabinet(); };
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

    setup.onPlay = [this] (const GuitarPreferences& p) { play (p); };
    setup.onShowAudioSettings = [this] { if (onShowAudioSettings) onShowAudioSettings(); };
    recordBar.onStatus = [this] (const juce::String& s) { notice (s); };
    recordBar.onProblem = [this] (const juce::String& s) { notice (s); problem (s); };

    for (auto c : std::initializer_list<juce::Component*> { &browser, &previousButton, &nextButton, &saveButton, &compactButton, &liveButton, title.get(), tuner.get(),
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
        browser.refresh();

        double ms = getDeviceLatencyMs != nullptr ? getDeviceLatencyMs() : 0.0;
        const bool running = ms > 0.0;

        for (auto p : track->pluginList.getPlugins())
            if (p->isEnabled())
                ms += p->getLatencySeconds() * 1000.0;

        if (const auto text = running ? juce::String (ms, 1) + " ms" : juce::String ("-"); text != latencyText)
        {
            latencyText = text;
            repaint (latencyArea);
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

void GuitarView::play (const GuitarPreferences& p)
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

    guitar::setListening (*recorder, *t, true);
    showSetup (false);
    timerCallback();
    status (p.headphones ? "Suona: la chitarra passa da " + guitar::getSoundName (*t)
                         : juce::String::fromUTF8 ("Suona: il volume \xc3\xa8 basso. Alzalo piano da Uscita, e se fischia abbassa"));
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

    edit->getUndoManager().beginNewTransaction ("Suono: " + s.name);
    const auto r = guitar::applySound (*track, s);
    title->set (guitar::getSoundName (*track), guitar::isSoundModified (*track));
    r.wasOk() ? status ("Suono: " + s.name) : notice (r.getErrorMessage());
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

    m.addItem ("Salva come nuovo suono...", [this] { askSoundName(); });
    m.addSeparator();
    m.addItem ("Apri la cartella dei suoni", [this]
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
        ask ("Eliminare il suono?", "\"" + s.name + juce::String::fromUTF8 ("\" non sar\xc3\xa0 pi\xc3\xb9 disponibile in nessun progetto. "
                                                                   "Quelli che lo usano gi\xc3\xa0 non cambiano."), "Elimina", [this, s]
        {
            const bool done = s.file.moveToTrash() || s.file.deleteFile();
            browser.rebuild();
            status (done ? "Suono eliminato: " + s.name : "Non riesco a eliminare " + s.file.getFullPathName());
        });
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ position.x, position.y, 1, 1 }));
}

void GuitarView::askSoundName()
{
    auto* window = new juce::AlertWindow ("Salva il suono", "Nome del suono:", juce::MessageBoxIconType::NoIcon, this);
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
        return ask ("Sostituire il suono?", juce::String::fromUTF8 ("Esiste gi\xc3\xa0 un suono \"") + file.getFileNameWithoutExtension() + "\".",
                    "Sostituisci", [this, name] { saveSound (name, true); });

    edit->getUndoManager().beginNewTransaction ("Salva suono");
    const auto r = guitar::saveSound (*track, name);
    browser.rebuild();
    title->set (guitar::getSoundName (*track), guitar::isSoundModified (*track));
    status (r.wasOk() ? "Suono salvato: " + guitar::getSoundName (*track) : r.getErrorMessage());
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

    if (track == nullptr || settingUp)
        return;

    drawCard (g, latencyArea, colours::panel);
    auto r = latencyArea.reduced (14, 5);
    g.setColour (colours::text);
    g.setFont (fonts::mono (12.0f));
    g.drawText (latencyText, r.removeFromTop (17), juce::Justification::centredLeft);
    g.setColour (colours::textDim);
    g.setFont (fonts::ui (11.0f));
    g.drawText ("ritardo stimato", r, juce::Justification::centredLeft);
}

void GuitarView::resized()
{
    auto r = getLocalBounds();
    setup.setBounds (r);
    toneWelcome.setBounds (r.withTrimmedLeft (metrics::browserWidth));
    browser.setBounds (r.removeFromLeft (metrics::browserWidth));

    r.reduce (16, 14);
    auto header = r.removeFromTop (headerHeight);
    const auto square = [] (juce::Rectangle<int> a) { return a.withSizeKeepingCentre (36, 36); };
    previousButton.setBounds (square (header.removeFromLeft (36)));
    header.removeFromLeft (8);
    title->setBounds (header.removeFromLeft (juce::jlimit (180, 250, header.getWidth() / 4)));
    header.removeFromLeft (8);
    nextButton.setBounds (square (header.removeFromLeft (36)));
    header.removeFromLeft (8);
    saveButton.setBounds (square (header.removeFromLeft (36)));
    liveButton.setBounds (square (header.removeFromRight (36)));
    header.removeFromRight (8);
    compactButton.setBounds (square (header.removeFromRight (36)));
    header.removeFromRight (8);
    latencyArea = header.removeFromRight (124);
    header.removeFromRight (8);
    tuner->setBounds (header.removeFromRight (juce::jmin (348, header.getWidth() - 8)));

    r.removeFromTop (gap);
    toneList.setBounds (r);
    recordBar.setBounds (r.removeFromBottom (juce::jmin (recordHeight, r.getHeight() / 6)));
    r.removeFromBottom (gap);
    chain->setBounds (r.removeFromBottom (juce::jmin (chainHeight, r.getHeight() / 4)));
    r.removeFromBottom (gap);
    input->setBounds (r.removeFromLeft (columnWidth));
    r.removeFromLeft (gap);
    output->setBounds (r.removeFromRight (columnWidth));
    r.removeFromRight (gap);
    panel->setBounds (r);
}

} // namespace sonora
