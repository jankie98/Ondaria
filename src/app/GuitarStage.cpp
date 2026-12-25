/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarStage.h"
#include "Dots.h"
#include "GuitarGear.h"
#include "Surface.h"
#include "devices/AmpDevices.h"
#include "session/ParameterEdit.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    devices::TunerDevice* tunerOf (GuitarRemote& r)
    {
        auto t = r.getGuitar();
        return t != nullptr ? guitar::getTuner (*t) : nullptr;
    }

    constexpr juce::uint32 messageMs = 4000;

    bool isMuted (GuitarRemote& r)
    {
        auto tuner = tunerOf (r);
        return tuner != nullptr && tuner->isMuted();
    }

    bool isListening (GuitarRemote& r)
    {
        auto t = r.getGuitar();
        return t != nullptr && guitar::getInputDevice (*t) != nullptr && guitar::isListening (*t);
    }

    bool hasInput (GuitarRemote& r)
    {
        auto t = r.getGuitar();
        return t != nullptr && guitar::getInputDevice (*t) != nullptr;
    }

    void toggleListening (GuitarRemote& r)
    {
        if (auto t = r.getGuitar(); hasInput (r) && r.getRecorder() != nullptr)
            guitar::setListening (*r.getRecorder(), *t, ! guitar::isListening (*t));
    }

    template <typename Type>
    Type* findModule (te::AudioTrack& t)
    {
        for (auto p : guitar::getModules (t))
            if (auto m = dynamic_cast<Type*> (p))
                return m;

        return nullptr;
    }

    bool isRecording (GuitarRemote& r)
    {
        auto t = r.getGuitar();
        return t != nullptr && t->edit.getTransport().isRecording();
    }
}

//==============================================================================
class GuitarLive::Pad final : public juce::Button
{
public:
    Pad() : juce::Button ("Suono") { setWantsKeyboardFocus (false); }

    void set (const guitar::Sound* s, int newNumber, juce::Colour c)
    {
        const auto newName = s != nullptr ? s->name : juce::String();

        if (newName == name && newNumber == number && c == colour)
            return;

        name = newName;
        character = s != nullptr ? s->character : juce::String();
        number = newNumber;
        colour = c;
        setEnabled (s != nullptr);
        repaint();
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();

        if (name.isEmpty())
            return surface::well (g, getLocalBounds().toFloat(), 14.0f);

        // Quello che suona: una tinta leggera e il contorno, non una lastra di colore
        const auto area = getLocalBounds().toFloat();
        surface::raised (g, area, 14.0f, over, down, on ? colours::background.interpolatedWith (theme::fill (colour), 0.24f) : juce::Colour());

        if (on)
            surface::ring (g, area.withTrimmedBottom (1.5f), 14.0f, theme::fill (colour), 1.5f);

        auto r = getLocalBounds().reduced (22, 14);
        g.setFont (fonts::mono (13.0f));
        g.setColour (on ? colours::textMid : colours::textDim);
        g.drawText (juce::String (number), r, juce::Justification::topRight);
        auto words = r.withSizeKeepingCentre (r.getWidth(), 92);
        g.setColour (colours::text);
        g.setFont (fonts::ui (24.0f, fonts::Weight::semibold));
        g.drawFittedText (name, words.removeFromTop (62), juce::Justification::bottomLeft, 2, 0.9f);
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (15.0f));
        g.drawText (character, words, juce::Justification::centredLeft, true);
    }

private:
    juce::String name, character;
    int number = 0;
    juce::Colour colour;
};

/** Interruttore grande con il suo punto acceso o spento. */
class GuitarLive::EffectButton final : public juce::Button
{
public:
    EffectButton (const juce::String& label, te::Plugin* p) : juce::Button (label), plugin (p) { setWantsKeyboardFocus (false); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();
        const auto r = getLocalBounds().toFloat();
        surface::raised (g, r, 12.0f, over, down);

        if (on)
            surface::ring (g, r.withTrimmedBottom (1.5f), 12.0f, colour, 2.0f);

        auto c = getLocalBounds().withSizeKeepingCentre (getWidth() - 12, 58);
        surface::led (g, c.removeFromTop (18).toFloat().getCentre(), 15.0f, colour, on);
        g.setColour (on ? colours::text : colours::textMid);
        g.setFont (fonts::ui (17.0f, fonts::Weight::medium));
        g.drawFittedText (getName(), c.withTrimmedTop (8), juce::Justification::centred, 1, 0.8f);
    }

    te::Plugin::Ptr plugin;             ///< vuoto per Ascolto e Muto e accorda
    std::function<bool()> isOn;
    juce::Colour colour { gear::amber };
};

/** Il volume della traccia, da prendere con un dito. */
class GuitarLive::VolumeFader final : public juce::Component
{
public:
    explicit VolumeFader (te::VolumeAndPanPlugin& p) : keepAlive (&p), param (p.volParam) {}
    ~VolumeFader() override             { endGesture(); }

    void refresh()
    {
        if (! juce::approximatelyEqual (shown, param->getCurrentNormalisedValue()))
            repaint();
    }

    juce::String getText() const        { return param->getCurrentValueAsStringWithLabel(); }

    void paint (juce::Graphics& g) override
    {
        shown = param->getCurrentNormalisedValue();

        // Lo stesso fader del mixer, piu' grande
        const auto r = getLocalBounds().toFloat().reduced (2.0f, 0.0f);
        const float cap = 26.0f, y = juce::jmap (shown, r.getBottom() - cap * 0.5f - 3.0f, r.getY() + cap * 0.5f + 1.0f);
        surface::rail (g, r.withSizeKeepingCentre (8.0f, r.getHeight()), y, true);
        surface::faderCap (g, juce::Rectangle<float> (r.getWidth(), cap).withCentre ({ r.getCentreX(), y }), theme::fill (colour), true, dragging);
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        param->getEdit().getUndoManager().beginNewTransaction ("Volume");
        before = param->getCurrentExplicitValue();
        start = param->getCurrentNormalisedValue();
        dragging = true;
        param->parameterChangeGestureBegin();
    }

    // Conta lo spostamento, non il punto toccato: un tocco per sbaglio non fa saltare il volume
    void mouseDrag (const juce::MouseEvent& e) override
    {
        param->setNormalisedParameter (juce::jlimit (0.0f, 1.0f, start - (float) e.getDistanceFromDragStartY() / (float) juce::jmax (1, getHeight() - 30)), juce::sendNotification);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override         { endGesture(); }

    juce::Colour colour { gear::amber };

private:
    void endGesture()
    {
        if (std::exchange (dragging, false))
        {
            param->parameterChangeGestureEnd();
            parameters::recordChange (*param, before);
        }
    }

    te::Plugin::Ptr keepAlive;
    te::AutomatableParameter::Ptr param;
    float shown = -1.0f, before = 0.0f, start = 0.0f;
    bool dragging = false;
};

//==============================================================================
GuitarLive::GuitarLive (GuitarRemote& r)
    : remote (r), closeButton (juce::String::fromUTF8 ("Esci dalla modalit\xc3\xa0 live (Esc)"), icons::close()),
      previousPage ("Preset precedenti", icons::chevron (-1)), nextPage ("Altri preset", icons::chevron (1))
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
    tuner.setLarge (true);
    tuner.onToggleMute = [this] { remote.toggleMute(); };

    for (int i = 0; i < padsPerPage; ++i)
    {
        auto pad = std::make_unique<Pad>();
        pad->onClick = [this, i]
        {
            const auto index = (size_t) (page * padsPerPage + i);

            if (const auto& all = remote.getSounds(); index < all.size())
                remote.chooseSound (guitar::Sound (all[index]));
        };
        addAndMakeVisible (*pad);
        pads.push_back (std::move (pad));
    }

    recordButton.setBaseColour (colours::record);
    recordButton.setOnColours (colours::record, colours::ink);
    recordButton.setToggleState (true, juce::dontSendNotification);
    recordButton.onClick = [this] { remote.record(); };
    closeButton.onClick = [this] { remote.setLiveView (false); };
    previousPage.onClick = [this] { showPage (page - 1); };
    nextPage.onClick = [this] { showPage (page + 1); };

    for (auto* b : { &closeButton, &previousPage, &nextPage })
        b->setDrawsBackground (true);

    for (auto c : std::initializer_list<juce::Component*> { &recordButton, &closeButton, &previousPage, &nextPage, &meter, &tuner })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (c);
    }
}

GuitarLive::~GuitarLive() = default;

void GuitarLive::trackChanged()
{
    effects.clear();
    volume.reset();
    meter.setMeasurer (nullptr);
    soundName = {};

    // Senza chitarra non c'e' niente da suonare
    if (isVisible() && remote.getGuitar() == nullptr)
        remote.setLiveView (false);
}

void GuitarLive::showMessage (const juce::String& s)
{
    message = s;
    messageEnd = juce::Time::getMillisecondCounter() + messageMs;
    repaint (titleArea);
}

void GuitarLive::showPage (int newPage)
{
    const int count = (int) remote.getSounds().size();
    page = juce::jlimit (0, juce::jmax (0, (count - 1) / padsPerPage), newPage);
}

void GuitarLive::rebuildEffects()
{
    auto& track = *remote.getGuitar();
    effects.clear();

    const auto add = [this, &track] (const juce::String& name, te::Plugin* p, std::function<bool()> isOn, std::function<void()> toggle)
    {
        auto b = std::make_unique<EffectButton> (name, p);
        b->colour = track.getColour();
        b->isOn = std::move (isOn);
        b->onClick = std::move (toggle);
        addAndMakeVisible (*b);
        effects.push_back (std::move (b));
    };

    // Gli effetti che si toccano suonando; ampli, cassa e gate restano com'erano
    for (auto p : guitar::getModules (track))
        if (effects.size() < 5 && ! guitar::isAmp (*p) && dynamic_cast<devices::CabinetDevice*> (p) == nullptr
             && dynamic_cast<devices::NoiseGateDevice*> (p) == nullptr && dynamic_cast<te::EqualiserPlugin*> (p) == nullptr)
            add (guitar::getModuleName (*p), p, [p] { return p->isEnabled(); }, [p]
            {
                p->edit.getUndoManager().beginNewTransaction ("Accendi o spegni " + guitar::getModuleName (*p));
                p->setEnabled (! p->isEnabled());
            });

    add ("Ascolto", nullptr, [this] { return isListening (remote); }, [this] { toggleListening (remote); });

    if (tunerOf (remote) != nullptr)
        add ("Muto e accorda", nullptr, [this] { return isMuted (remote); }, [this] { remote.toggleMute(); });

    resized();
}

void GuitarLive::refresh()
{
    auto track = remote.getGuitar();

    if (track == nullptr)
        return;

    if (volume == nullptr)
        if (auto fader = track->getVolumePlugin())
        {
            volume = std::make_unique<VolumeFader> (*fader);
            volume->colour = track->getColour();
            addAndMakeVisible (*volume);
            auto level = track->getLevelMeterPlugin();
            meter.setMeasurer (level != nullptr ? &level->measurer : nullptr);
            resized();
        }

    // Se la catena cambia da un'altra parte, cambiano anche gli interruttori
    const auto modules = guitar::getModules (*track);

    if (effects.empty() || std::any_of (effects.begin(), effects.end(), [&modules] (auto& e) { return e->plugin != nullptr && ! modules.contains (e->plugin.get()); }))
        rebuildEffects();

    for (auto& e : effects)
        e->setToggleState (e->isOn(), juce::dontSendNotification);

    const auto& sounds = remote.getSounds();
    const auto current = guitar::getSoundName (*track);
    int index = -1;

    for (int i = 0; i < (int) sounds.size() && index < 0; ++i)
        if (sounds[(size_t) i].name == current)
            index = i;

    // Un suono scelto con le frecce porta con se' la sua pagina
    if (current != soundName && index >= 0)
        page = index / padsPerPage;

    showPage (page);
    const auto text = index >= 0 ? "Preset " + juce::String (index + 1) + " di " + juce::String (sounds.size()) : juce::String ("Preset non salvato");

    if (current != soundName || text != position)
    {
        soundName = current;
        position = text;
        repaint (titleArea);
    }

    for (int i = 0; i < padsPerPage; ++i)
    {
        const int n = page * padsPerPage + i;
        pads[(size_t) i]->set (n < (int) sounds.size() ? &sounds[(size_t) n] : nullptr, i + 1, track->getColour());
        pads[(size_t) i]->setToggleState (n == index, juce::dontSendNotification);
    }

    const bool several = (int) sounds.size() > padsPerPage;

    if (several != previousPage.isVisible())
    {
        previousPage.setVisible (several);
        nextPage.setVisible (several);
        resized();
    }

    if (message.isNotEmpty() && juce::Time::getMillisecondCounter() > messageEnd)
    {
        message = {};
        repaint (titleArea);
    }

    if (volume != nullptr)
        volume->refresh();

    if (++ticks % 2 == 0)
    {
        tuner.refresh (track);
        repaint (volumeArea);
    }

    recordButton.setEnabled (hasInput (remote));
    recordButton.setButtonText (isRecording (remote) ? "Ferma" : "Registra");
}

void GuitarLive::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    // Il preset sul display grande: si legge da lontano, e i messaggi escono li' sotto
    surface::display (g, titleArea.toFloat(), 12.0f);
    auto r = titleArea.reduced (20, 10);
    g.setColour (message.isNotEmpty() ? theme::lit (colours::warning) : colours::displayDim);
    g.setFont (fonts::ui (15.0f));
    g.drawFittedText (message.isNotEmpty() ? message : position, r.removeFromBottom (22), juce::Justification::centredLeft, 1, 0.7f);
    float pitch = juce::jmin (6.0f, (float) r.getHeight() / 8.5f);

    while (pitch > 2.5f && dots::textWidth (soundName, pitch) > (float) r.getWidth())
        pitch -= 0.5f;

    dots::text (g, dots::fit (soundName, pitch, (float) r.getWidth()), r.toFloat(), pitch, colours::displayWarm, juce::Justification::centredLeft, juce::Colour());

    surface::panel (g, volumeArea.toFloat(), 14.0f);
    g.setColour (colours::text);
    g.setFont (fonts::ui (16.0f, fonts::Weight::medium));
    g.drawText ("Volume", volumeArea.withHeight (54), juce::Justification::centred);

    if (volume != nullptr)
    {
        g.setFont (fonts::mono (15.0f));
        g.drawText (volume->getText(), volumeArea.withTop (volumeArea.getBottom() - 50), juce::Justification::centred);
    }
}

void GuitarLive::resized()
{
    auto r = getLocalBounds().reduced (juce::jlimit (16, 32, getWidth() / 40));
    constexpr int space = 16, side = 150;
    auto top = r.removeFromTop (juce::jlimit (84, 112, r.getHeight() / 8));
    closeButton.setBounds (top.removeFromRight (64).withSizeKeepingCentre (64, 64));
    top.removeFromRight (28);
    tuner.setBounds (top.removeFromRight (top.getWidth() * 45 / 100));
    top.removeFromRight (space);
    titleArea = top;
    r.removeFromTop (26);

    auto bottom = r.removeFromBottom (juce::jlimit (84, 112, r.getHeight() / 6));
    r.removeFromBottom (22);
    recordButton.setBounds (bottom.removeFromRight (side));
    bottom.removeFromRight (space);

    if (const int n = (int) effects.size(); n > 0)
        for (int i = 0, w = (bottom.getWidth() - (n - 1) * space) / n; i < n; ++i)
            effects[(size_t) i]->setBounds (bottom.getX() + i * (w + space), bottom.getY(), w, bottom.getHeight());

    volumeArea = r.removeFromRight (side);
    r.removeFromRight (22);
    auto v = volumeArea.withTrimmedTop (54).withTrimmedBottom (56).reduced (24, 0);
    meter.setBounds (v.removeFromRight (14));

    if (volume != nullptr)
        volume->setBounds (v.withTrimmedRight (18));

    if (previousPage.isVisible())
    {
        previousPage.setBounds (r.removeFromLeft (44));
        nextPage.setBounds (r.removeFromRight (44));
        r.reduce (space, 0);
    }

    const int w = (r.getWidth() - 3 * space) / 4, h = (r.getHeight() - space) / 2;

    for (int i = 0; i < padsPerPage; ++i)
        pads[(size_t) i]->setBounds (r.getX() + (i % 4) * (w + space), r.getY() + (i / 4) * (h + space), w, h);
}

bool GuitarLive::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)                                       { remote.setLiveView (false); return true; }
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::upKey)         { remote.stepSound (-1); return true; }
    if (key == juce::KeyPress::rightKey || key == juce::KeyPress::downKey)      { remote.stepSound (1); return true; }

    if (const int n = (int) key.getTextCharacter() - '1'; n >= 0 && n < padsPerPage && pads[(size_t) n]->isEnabled())
    {
        pads[(size_t) n]->onClick();
        return true;
    }

    return false;
}

//==============================================================================
namespace
{
    class CompactWindow final : public juce::DocumentWindow
    {
    public:
        explicit CompactWindow (GuitarRemote& r)
            : DocumentWindow ("Guitar Studio", colours::background, DocumentWindow::closeButton), remote (r)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new GuitarCompact (r), true);
            setResizable (true, false);
            setResizeLimits (460, 330, 900, 640);
            const auto screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();

            if (screen != nullptr)
                setTopLeftPosition (screen->userBounds.toNearestInt().getBottomRight() - juce::Point<int> (getWidth() + 40, getHeight() + 60));

            setAlwaysOnTop (true);
            setVisible (true);
        }

        void closeButtonPressed() override      { remote.setCompactView (false); }

    private:
        GuitarRemote& remote;
    };
}

std::unique_ptr<juce::DocumentWindow> GuitarCompact::createWindow (GuitarRemote& r)
{
    return std::make_unique<CompactWindow> (r);
}

GuitarCompact::GuitarCompact (GuitarRemote& r)
    : remote (r), previousButton ("Preset precedente", icons::chevron (-1)), nextButton ("Preset successivo", icons::chevron (1)),
      pinButton ("Resta sopra alle altre finestre", icons::pin()), liveButton (juce::String::fromUTF8 ("Modalit\xc3\xa0 live a schermo intero"), icons::expand())
{
    setOpaque (true);

    for (auto* b : { &previousButton, &nextButton })
        b->setDrawsBackground (true);

    previousButton.onClick = [this] { remote.stepSound (-1); };
    nextButton.onClick = [this] { remote.stepSound (1); };

    soundButton.onClick = [this]
    {
        auto track = remote.getGuitar();

        if (track == nullptr)
            return;

        juce::PopupMenu m;
        const auto current = guitar::getSoundName (*track);

        for (auto& s : remote.getSounds())
            m.addItem (s.name, true, s.name == current, [this, s] { remote.chooseSound (s); });

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (soundButton).withDeletionCheck (*this));
    };

    pinButton.setActiveColour (colours::accent);
    pinButton.setToggleState (true, juce::dontSendNotification);
    pinButton.onClick = [this]
    {
        if (auto w = findParentComponentOfClass<juce::DocumentWindow>())
        {
            w->setAlwaysOnTop (! w->isAlwaysOnTop());
            pinButton.setToggleState (w->isAlwaysOnTop(), juce::dontSendNotification);
        }
    };
    liveButton.onClick = [this]
    {
        // La finestra si chiude, e con lei questo oggetto: resta il telecomando
        auto& r2 = remote;
        r2.setCompactView (false);
        r2.setLiveView (true);
    };

    recordButton.setOnColours (colours::record, colours::ink);
    recordButton.setToggleState (true, juce::dontSendNotification);
    recordButton.onClick = [this] { remote.record(); };

    listenButton.setBaseColour (colours::panelLight);
    listenButton.setOnColours (gear::amber, colours::ink);
    listenButton.setTooltip (juce::String::fromUTF8 ("Senti la chitarra attraverso la catena. Con le casse accese pu\xc3\xb2 fischiare"));
    listenButton.onClick = [this]
    {
        toggleListening (remote);
    };

    muteButton.setBaseColour (colours::panel);
    muteButton.setOnColours (gear::amber, colours::ink);
    muteButton.setTooltip ("Zittisce la chitarra e lascia acceso l'accordatore");
    muteButton.onClick = [this] { remote.toggleMute(); };

    tuner.onToggleMute = [this] { remote.toggleMute(); };

    for (auto c : std::initializer_list<juce::Component*> { &previousButton, &nextButton, &pinButton, &liveButton, &soundButton, &recordButton,
                                                            &listenButton, &muteButton, &tuner, &output })
        addAndMakeVisible (c);

    setSize (520, 356);
}

GuitarCompact::~GuitarCompact() = default;

void GuitarCompact::trackChanged()
{
    controls.clear();
    shownModules.clear();
    shownAmp = nullptr;
    output.setMeasurer (nullptr);
    input.reset();
}

void GuitarCompact::showMessage (const juce::String& s)
{
    message = s;
    messageEnd = juce::Time::getMillisecondCounter() + messageMs;
    repaint (panelArea);

    for (auto& c : controls)
        c->setVisible (false);
}

void GuitarCompact::rebuildControls()
{
    auto& track = *remote.getGuitar();
    controls.clear();

    const auto add = [this, &track] (te::AutomatableParameter::Ptr p, const juce::String& title)
    {
        if (p == nullptr)
            return;

        auto c = std::make_unique<ParameterControl> (p, te::RackType::Ptr());
        c->setLarge (true);
        c->setTitle (title);
        c->setColour (gear::knobColour (gear::lookOf (devices::AmpDevice::xmlTypeName).colour, (int) controls.size()));
        addAndMakeVisible (*c);
        controls.push_back (std::move (c));
    };

    shownAmp = guitar::getAmp (track);

    if (auto amp = dynamic_cast<devices::AmpDevice*> (shownAmp.get()))
    {
        add (&amp->gain, "Gain");
        add (&amp->treble, "Alti");
    }
    else if (auto nam = dynamic_cast<devices::NamDevice*> (shownAmp.get()))
    {
        add (&nam->input, "Ingresso");
        add (&nam->treble, "Alti");
    }

    if (auto reverb = findModule<te::ReverbPlugin> (track))
        add (reverb->wetParam, "Riverbero");

    if (auto fader = track.getVolumePlugin())
        add (fader->volParam, "Volume");

    auto level = track.getLevelMeterPlugin();
    output.setMeasurer (level != nullptr ? &level->measurer : nullptr);
    resized();
}

void GuitarCompact::refresh()
{
    auto track = remote.getGuitar();

    if (track == nullptr)
        return;

    if (const auto modules = guitar::getModules (*track); controls.empty() || modules != shownModules || shownAmp.get() != guitar::getAmp (*track))
    {
        rebuildControls();
        shownModules = modules;
    }

    if (input == nullptr)
        input = std::make_unique<InputLevel> (track->edit.engine);

    if (auto d = guitar::getInputDevice (*track); d != input->getDevice())
        input->connect (d);

    input->update();
    repaint (inputArea);

    if (message.isNotEmpty() && juce::Time::getMillisecondCounter() > messageEnd)
    {
        message = {};
        repaint (panelArea);
    }

    for (auto& c : controls)
    {
        c->setVisible (message.isEmpty());
        c->refresh();
    }

    if (++ticks % 2 == 0)
        tuner.refresh (track);

    if (ticks % 8 == 0)
        soundButton.set (guitar::getSoundName (*track), guitar::isSoundModified (*track));

    listenButton.setToggleState (isListening (remote), juce::dontSendNotification);
    listenButton.setEnabled (hasInput (remote));
    recordButton.setEnabled (hasInput (remote));
    muteButton.setToggleState (isMuted (remote), juce::dontSendNotification);
    recordButton.setButtonText (isRecording (remote) ? "Ferma" : "Registra");
}

void GuitarCompact::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    surface::panel (g, panelArea.toFloat(), 10.0f);

    if (message.isNotEmpty())
    {
        g.setColour (colours::warning);
        g.setFont (fonts::ui (15.0f, fonts::Weight::medium));
        g.drawFittedText (message, panelArea.reduced (56, 10), juce::Justification::centred, 3);
    }

    // Livello d'ingresso, a puntini come quello d'uscita
    dots::Grid grid (g, inputArea.toFloat(), 6.0f);
    grid.addAll();
    grid.fill (colours::ledOff.withMultipliedAlpha (0.6f));

    if (input != nullptr)
    {
        const float level = input->getLevel();
        const int lit = juce::roundToInt ((float) grid.rows * juce::jlimit (0.0f, 1.0f, (level + 60.0f) / 66.0f));
        grid.add (0, grid.rows - lit, grid.columns, lit);
        grid.fill (theme::lit (level > guitarlevel::high ? colours::record : colours::play));
    }
}

void GuitarCompact::resized()
{
    auto r = getLocalBounds().reduced (14);
    auto top = r.removeFromTop (44);
    liveButton.setBounds (top.removeFromRight (30).withSizeKeepingCentre (30, 30));
    pinButton.setBounds (top.removeFromRight (30).withSizeKeepingCentre (30, 30));
    top.removeFromRight (8);
    previousButton.setBounds (top.removeFromLeft (44));
    top.removeFromLeft (8);
    nextButton.setBounds (top.removeFromRight (44));
    top.removeFromRight (8);
    soundButton.setBounds (top);
    r.removeFromTop (12);
    tuner.setBounds (r.removeFromTop (44));
    r.removeFromTop (12);

    auto bottom = r.removeFromBottom (44);
    r.removeFromBottom (12);
    muteButton.setBounds (bottom.removeFromRight (130));
    bottom.removeFromRight (8);
    listenButton.setBounds (bottom.removeFromRight (130));
    bottom.removeFromRight (8);
    recordButton.setBounds (bottom);

    panelArea = r;
    r.reduce (22, 14);
    inputArea = r.removeFromLeft (10);
    output.setBounds (r.removeFromRight (18));
    r.reduce (10, 0);

    if (const int n = (int) controls.size(); n > 0)
        for (int i = 0, w = r.getWidth() / n; i < n; ++i)
            controls[(size_t) i]->setBounds (r.getX() + i * w, r.getCentreY() - juce::jmin (112, r.getHeight()) / 2, w, juce::jmin (112, r.getHeight()));
}

} // namespace sonora
