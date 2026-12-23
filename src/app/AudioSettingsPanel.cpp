/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "AudioSettingsPanel.h"
#include "Animation.h"
#include "GuitarPanels.h"
#include "session/Diagnostics.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    constexpr int panelWidth = 880, panelHeight = 600, navWidth = 200;
    constexpr int labelHeight = 18, controlHeight = 36, rowHeight = 52, rowGap = 10;
    const juce::String midiOffKey ("ondariaMidiSpenti");

    juce::String utf8 (const char* s)       { return juce::String::fromUTF8 (s); }

    void drawHeading (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, const juce::String& hint)
    {
        g.setColour (colours::text);
        g.setFont (fonts::ui (18.0f, fonts::Weight::semibold));
        g.drawText (title, r.removeFromTop (24), juce::Justification::centredLeft);
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (12.5f));
        g.drawFittedText (hint, r.withTrimmedTop (4).removeFromTop (18), juce::Justification::centredLeft, 1, 0.9f);
    }

    void drawLabel (juce::Graphics& g, juce::Rectangle<int> control, const juce::String& text)
    {
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.5f, fonts::Weight::medium));
        g.drawText (text, control.withY (control.getY() - labelHeight - 4).withHeight (labelHeight), juce::Justification::centredLeft);
    }

    /** Il cursore passa alla riga: se lo si toglie e basta, JUCE lo mette nella prima casella. */
    void leave (juce::TextEditor& box)
    {
        if (auto row = box.getParentComponent())
            row->grabKeyboardFocus();
    }

    /** Casella per il nome di un ingresso o di un'uscita: vuota torna al nome di partenza. */
    void setUpNameBox (juce::TextEditor& box, const juce::String& name, std::function<void (const juce::String&)> onDone)
    {
        box.setFont (fonts::ui (13.5f));
        box.setIndents (10, 0);
        box.setJustification (juce::Justification::centredLeft);
        box.setColour (juce::TextEditor::backgroundColourId, colours::panel);
        box.setSelectAllWhenFocused (true);
        box.setText (name, false);
        box.onFocusLost = [&box, onDone] { onDone (box.getText()); };
        box.onReturnKey = [&box] { leave (box); };
        box.onEscapeKey = [&box, name] { box.setText (name, false); leave (box); };
    }
}

juce::StringArray loadMidiInputsOff (te::Engine& e)
{
    auto off = juce::StringArray::fromLines (e.getPropertyStorage().getPropertiesFile().getValue (midiOffKey));
    off.removeEmptyStrings();
    return off;
}

//==============================================================================
class AudioSettingsPanel::NavButton final : public juce::Button
{
public:
    NavButton (const juce::String& name, Page p) : juce::Button (name), target (p) {}

    void setDetail (const juce::String& s)
    {
        if (std::exchange (detail, s) != s)
            repaint();
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds();

        if (getToggleState() || over)
        {
            g.setColour (getToggleState() ? colours::hover : colours::panelLight);
            g.fillRoundedRectangle (r.toFloat(), 8.0f);
        }

        r = r.reduced (12, 8);
        g.setColour (colours::text);
        g.setFont (fonts::ui (13.5f, fonts::Weight::medium));
        g.drawText (getName(), r.removeFromTop (18), juce::Justification::centredLeft);
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (11.5f));
        g.drawText (detail, r, juce::Justification::centredLeft, true);
    }

    const Page target;

private:
    juce::String detail;
};

/** Mostra la scelta di adesso; il clic apre il menu. */
class AudioSettingsPanel::SelectButton final : public juce::Button
{
public:
    explicit SelectButton (const juce::String& name) : juce::Button (name) {}

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds();
        g.setColour (over || down ? colours::hover : colours::panel);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        r.reduce (12, 0);
        icons::draw (g, icons::chevron (0), r.removeFromRight (12).withSizeKeepingCentre (12, 12).toFloat(), colours::textDim);
        g.setColour (colours::text);
        g.setFont (fonts::ui (13.5f));
        g.drawText (getButtonText(), r.withTrimmedRight (8), juce::Justification::centredLeft, true);
    }
};

//==============================================================================
/** Uno o due ingressi vicini, da usare da soli o uniti in stereo. */
class AudioSettingsPanel::InputRow final : public juce::Component
{
public:
    InputRow (AudioSettingsPanel& p, int first, bool hasPair) : panel (p), pair (hasPair)
    {
        const bool stereo = hasPair && panel.layout.isStereo (first);

        for (int c = first; c < first + (hasPair && ! stereo ? 2 : 1); ++c)
        {
            auto line = std::make_unique<Line> (panel.engine);
            line->number = juce::String (c + 1) + (stereo ? "+" + juce::String (c + 2) : juce::String());
            setUpNameBox (line->name, panel.layout.getInputName (c, stereo), [this, c, stereo] (const juce::String& text)
            {
                if (text != panel.layout.getInputName (c, stereo))
                {
                    panel.layout.setInputName (c, stereo, text);
                    panel.layoutEdited();
                }
            });
            line->name.setTitle ("Nome dell'ingresso " + line->number);
            line->on.setOn (panel.layout.isInputOn (c));
            line->on.onChange = [this, c, l = line.get()]
            {
                panel.layout.setInputOn (c, l->on.isOn());
                panel.layoutEdited();
            };
            line->level.connect (recording::findAudioInput (panel.engine, "audio:#" + line->number));
            addAndMakeVisible (line->name);
            addAndMakeVisible (line->on);
            lines.push_back (std::move (line));
        }

        link.setButtonText (stereo ? "Dividi" : "Unisci in stereo");
        link.setBaseColour (colours::panel);
        link.onClick = [this, first, stereo]
        {
            panel.layout.setStereo (first, ! stereo);
            panel.layoutEdited();
        };
        addChildComponent (link);
        link.setVisible (hasPair);
        setSize (100, 16 + rowHeight * (int) lines.size());
    }

    void refresh()
    {
        for (auto& l : lines)
        {
            l->level.update();
            repaint (l->bar);
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::panel.interpolatedWith (colours::panelLight, 0.35f));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);

        for (auto& l : lines)
        {
            g.setColour (l->on.isOn() ? colours::textMid : colours::textDim);
            g.setFont (fonts::mono (12.5f));
            g.drawText (l->number, l->numberArea, juce::Justification::centredLeft);

            auto bar = l->bar.toFloat().withSizeKeepingCentre ((float) l->bar.getWidth(), 6.0f);
            g.setColour (colours::background);
            g.fillRoundedRectangle (bar, 3.0f);

            if (const float amount = juce::jlimit (0.0f, 1.0f, (l->level.getLevel() + 60.0f) / 60.0f); amount > 0.0f && l->on.isOn())
            {
                g.setColour (l->level.getHighest() > guitarlevel::clipping ? colours::record : colours::play);
                g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * amount)), 3.0f);
            }
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);

        if (pair)
            link.setBounds (r.removeFromRight (124).withSizeKeepingCentre (124, 32));

        r.removeFromRight (12);

        for (auto& l : lines)
        {
            auto line = r.removeFromTop (rowHeight);
            l->numberArea = line.removeFromLeft (40);
            l->name.setBounds (line.removeFromLeft (180).withSizeKeepingCentre (180, 32));
            l->on.setBounds (line.removeFromRight (30));
            l->bar = line.reduced (16, 0);
        }
    }

private:
    struct Line
    {
        explicit Line (te::Engine& e) : level (e) {}

        juce::String number;
        juce::TextEditor name;
        Switch on { {} };
        InputLevel level;
        juce::Rectangle<int> numberArea, bar;
    };

    AudioSettingsPanel& panel;
    const bool pair;
    std::vector<std::unique_ptr<Line>> lines;
    FlatButton link { {}, 12.0f };
};

/** Una coppia di uscite: nome, suono di prova e se il Master esce da li'. */
class AudioSettingsPanel::OutputRow final : public juce::Component
{
public:
    OutputRow (AudioSettingsPanel& p, te::WaveOutputDevice& d) : panel (p), id (d.getDeviceID())
    {
        const int first = juce::jmax (0, d.getLeftChannel());
        number = juce::String (first + 1) + (d.isStereoPair() ? "+" + juce::String (first + 2) : juce::String());

        setUpNameBox (name, panel.layout.getOutputName (first), [this, first] (const juce::String& text)
        {
            if (text != panel.layout.getOutputName (first))
            {
                panel.layout.setOutputName (first, text);
                panel.layoutEdited();
            }
        });
        name.setTitle ("Nome delle uscite " + number);

        test.setBaseColour (colours::panel);
        test.setTooltip ("Un secondo di suono da questa uscita. Tieni basso il volume");
        test.onClick = [this]
        {
            if (auto o = find())
                o->startTestTone();
        };

        const bool master = panel.engine.getDeviceManager().getDefaultWaveOutDevice() == &d;
        use.setButtonText (master ? "Master esce qui" : "Usa per il Master");
        use.setBaseColour (colours::panel);
        use.setOnColours (colours::accent, colours::ink);
        use.setToggleState (master, juce::dontSendNotification);
        use.onClick = [this]
        {
            if (panel.onBeforeDeviceChange)
                panel.onBeforeDeviceChange();

            panel.engine.getDeviceManager().setDefaultWaveOutDevice (id);
            panel.refreshLater();
        };

        for (auto c : std::initializer_list<juce::Component*> { &name, &test, &use })
            addAndMakeVisible (c);

        setSize (100, rowHeight + 8);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::panel.interpolatedWith (colours::panelLight, 0.35f));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
        g.setColour (colours::textMid);
        g.setFont (fonts::mono (12.5f));
        g.drawText (number, getLocalBounds().withTrimmedLeft (16), juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 0).withSizeKeepingCentre (getWidth() - 32, 32);
        r.removeFromLeft (52);
        use.setBounds (r.removeFromRight (132));
        r.removeFromRight (8);
        test.setBounds (r.removeFromRight (104));
        r.removeFromRight (16);
        name.setBounds (r);
    }

private:
    te::WaveOutputDevice* find() const
    {
        for (auto o : panel.engine.getDeviceManager().getWaveOutputDevices())
            if (o->getDeviceID() == id)
                return o;

        return nullptr;
    }

    AudioSettingsPanel& panel;
    const juce::String id;
    juce::String number;
    juce::TextEditor name;
    FlatButton test { "Prova suono", 12.0f }, use { {}, 12.0f };
};

/** Un controller: acceso o spento, con un punto che si illumina quando suona. */
class AudioSettingsPanel::MidiRow final : public juce::Component,
                                          private juce::MidiKeyboardState::Listener
{
public:
    MidiRow (AudioSettingsPanel& p, std::shared_ptr<te::MidiInputDevice> d) : panel (p), device (std::move (d))
    {
        device->keyboardState.addListener (this);
        on.setOn (device->isEnabled());
        on.onChange = [this]
        {
            auto off = loadMidiInputsOff (panel.engine);
            off.removeString (device->getName());

            if (! on.isOn())
                off.add (device->getName());

            panel.engine.getPropertyStorage().getPropertiesFile().setValue (midiOffKey, off.joinIntoString ("\n"));
            device->setEnabled (on.isOn());
            panel.refreshLater();
        };
        addAndMakeVisible (on);
        setSize (100, rowHeight);
    }

    ~MidiRow() override     { device->keyboardState.removeListener (this); }

    void refresh()
    {
        if (const bool now = juce::Time::getMillisecondCounter() - lastNote.load() < 250 && notes.load() > 0; std::exchange (lit, now) != now)
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        g.setColour (colours::panel.interpolatedWith (colours::panelLight, 0.35f));
        g.fillRoundedRectangle (r.toFloat(), 10.0f);
        r.reduce (16, 0);
        g.setColour (lit ? colours::play : colours::outline);
        g.fillEllipse (r.removeFromLeft (8).withSizeKeepingCentre (8, 8).toFloat());
        g.setColour (on.isOn() ? colours::text : colours::textDim);
        g.setFont (fonts::ui (13.5f));
        g.drawText (device->getName(), r.withTrimmedLeft (14).withTrimmedRight (48), juce::Justification::centredLeft, true);
    }

    void resized() override     { on.setBounds (getLocalBounds().reduced (16, 0).removeFromRight (30)); }

private:
    // Dal thread del MIDI
    void handleNoteOn (juce::MidiKeyboardState*, int, int, float) override
    {
        lastNote = juce::Time::getMillisecondCounter();
        ++notes;
    }

    void handleNoteOff (juce::MidiKeyboardState*, int, int, float) override {}

    AudioSettingsPanel& panel;
    std::shared_ptr<te::MidiInputDevice> device;
    Switch on { {} };
    std::atomic<juce::uint32> lastNote { 0 };
    std::atomic<int> notes { 0 };
    bool lit = false;
};

//==============================================================================
AudioSettingsPanel::AudioSettingsPanel (te::Engine& e) : engine (e)
{
    for (auto [name, target] : { std::pair { "Scheda", Page::card }, { "Ingressi", Page::inputs }, { "Uscite", Page::outputs }, { "MIDI", Page::midi } })
    {
        auto b = std::make_unique<NavButton> (name, target);
        b->onClick = [this, t = target] { setPage (t); };
        addAndMakeVisible (*b);
        nav.push_back (std::move (b));
    }

    inputCard = std::make_unique<SelectButton> ("Il suono entra da");
    outputCard = std::make_unique<SelectButton> ("Il suono esce da");
    inputCard->onClick = [this] { chooseCard (true); };
    outputCard->onClick = [this] { chooseCard (false); };

    buffer.onChange = [this] (int i) { auto c = config; c.bufferSize = buffers[i]; apply (c); };
    rate.onChange = [this] (int i) { auto c = config; c.sampleRate = rates[i]; apply (c); };
    mode.onChange = [this] (int i)
    {
        // Le schede hanno nomi diversi per ogni driver: si cerca quella che assomiglia di piu'
        auto c = config;
        c.typeName = modes[(size_t) i].typeName;
        const auto next = audiocards::list (engine.getDeviceManager().deviceManager, c.typeName);

        auto similar = [] (const std::vector<audiocards::Choice>& list, const juce::String& name)
        {
            const auto word = name.upToFirstOccurrenceOf (" ", false, false);

            for (auto& choice : list)
                if (word.isNotEmpty() && choice.device.containsIgnoreCase (word))
                    return choice.device;

            return list.empty() || name.isEmpty() ? juce::String() : list.front().device;
        };

        c.input = similar (next.inputs, config.input);
        c.output = similar (next.outputs, config.output);

        if (c.input.isEmpty() && c.output.isEmpty())
        {
            error = modes[(size_t) i].label + ": nessuna scheda disponibile in questo modo";
            return refreshLater();
        }

        apply (c);
    };

    diagnosticsButton.setBaseColour (colours::panel);
    diagnosticsButton.onClick = [this] { dismiss(); if (onShowDiagnostics) onShowDiagnostics(); };
    closeButton.setBaseColour (colours::panel);
    closeButton.onClick = [this] { dismiss(); };

    rowHolder.setWantsKeyboardFocus (true);
    viewport.setViewedComponent (&rowHolder, false);
    viewport.setScrollBarsShown (true, false);

    for (auto c : std::initializer_list<juce::Component*> { inputCard.get(), outputCard.get(), &buffer, &rate, &mode, &diagnosticsButton, &closeButton })
        addAndMakeVisible (c);

    addChildComponent (viewport);
    setWantsKeyboardFocus (true);
    engine.getDeviceManager().addChangeListener (this);
}

AudioSettingsPanel::~AudioSettingsPanel()
{
    engine.getDeviceManager().removeChangeListener (this);
}

void AudioSettingsPanel::show (Page p)
{
    error = {};
    scan();
    setPage (p);
    anim::fadeIn (*this, 120);
    toFront (true);
    grabKeyboardFocus();
}

void AudioSettingsPanel::dismiss()
{
    // Un nome ancora aperto si salva quando la casella perde il fuoco
    grabKeyboardFocus();
    setVisible (false);
}

void AudioSettingsPanel::visibilityChanged()
{
    if (isVisible())
    {
        startTimerHz (30);
    }
    else
    {
        stopTimer();
        rows.clear();
    }
}

void AudioSettingsPanel::scan()
{
    auto& dm = engine.getDeviceManager().deviceManager;
    modes = audiocards::getModes (dm);
    cards = audiocards::list (dm, dm.getCurrentAudioDeviceType());
}

void AudioSettingsPanel::setPage (Page p)
{
    page = p;
    viewport.setViewPosition (0, 0);
    refresh();
}

void AudioSettingsPanel::refresh()
{
    layout = recording::AudioLayout::load (engine);
    config = audiocards::getCurrent (engine.getDeviceManager().deviceManager);
    auto& dm = engine.getDeviceManager();
    int inputsOn = 0, midiOn = 0;

    for (auto d : dm.getWaveInputDevices())
        inputsOn += layout.shows (*d) ? 1 : 0;

    for (auto& m : dm.getMidiInDevices())
        midiOn += m->getDeviceType() == te::InputDevice::physicalMidiDevice && m->isEnabled() ? 1 : 0;

    auto master = dm.getDefaultWaveOutDevice();
    nav[0]->setDetail (config.output.isEmpty() ? juce::String ("Nessuna scheda") : labelFor (cards.outputs, config.output));
    nav[1]->setDetail (juce::String (inputsOn) + (inputsOn == 1 ? " acceso" : " accesi"));
    nav[2]->setDetail (master != nullptr ? "Master su " + layout.getOutputName (juce::jmax (0, master->getLeftChannel())) : juce::String ("Nessuna uscita"));
    nav[3]->setDetail (midiOn == 0 ? juce::String ("Nessun controller") : juce::String (midiOn) + (midiOn == 1 ? " attivo" : " attivi"));

    for (auto& b : nav)
        b->setToggleState (b->target == page, juce::dontSendNotification);

    for (auto c : std::initializer_list<juce::Component*> { inputCard.get(), outputCard.get(), &buffer, &rate, &mode })
        c->setVisible (page == Page::card);

    viewport.setVisible (page != Page::card);
    refreshCard();
    rebuildRows();
    resized();
    repaint();
}

void AudioSettingsPanel::refreshLater()
{
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AudioSettingsPanel> (this)]
    {
        if (safe != nullptr && safe->isVisible())
            safe->refresh();
    });
}

void AudioSettingsPanel::refreshCard()
{
    auto& dm = engine.getDeviceManager().deviceManager;
    inputCard->setButtonText (config.input.isEmpty() ? juce::String ("Nessun ingresso") : labelFor (cards.inputs, config.input));
    outputCard->setButtonText (config.output.isEmpty() ? juce::String ("Scegli...") : labelFor (cards.outputs, config.output));

    buffers = audiocards::getBufferSizes (dm);
    rates = audiocards::getSampleRates (dm);

    // Un valore fuori elenco, come quello deciso da un server JACK, va mostrato lo stesso
    if (config.bufferSize > 0 && ! buffers.contains (config.bufferSize))
    {
        buffers.add (config.bufferSize);
        buffers.sort();
    }

    if (config.sampleRate > 0.0 && ! rates.contains (config.sampleRate))
    {
        rates.add (config.sampleRate);
        rates.sort();
    }

    juce::StringArray names;

    for (auto b : buffers)
        names.add (juce::String (b));

    buffer.setOptions (names, buffers.indexOf (config.bufferSize));
    names.clear();

    for (auto r : rates)
        names.add ((juce::roundToInt (r) % 1000 == 0 ? juce::String (juce::roundToInt (r) / 1000) : juce::String (r / 1000.0, 1).replaceCharacter ('.', ',')));

    rate.setOptions (names, rates.indexOf (config.sampleRate));
    names.clear();
    int selected = 0;

    for (size_t i = 0; i < modes.size(); ++i)
    {
        names.add (modes[i].label);

        if (modes[i].typeName == config.typeName)
            selected = (int) i;
    }

    mode.setOptions (names, selected);
}

void AudioSettingsPanel::rebuildRows()
{
    rows.clear();

    auto& dm = engine.getDeviceManager();

    if (page == Page::inputs)
    {
        // Le coppie e i singoli sono gia' tutti nell'elenco del motore: basta il primo canale di ognuna
        juce::SortedSet<int> pairs, singles;

        for (auto d : dm.getWaveInputDevices())
            if (const auto& c = d->getChannels(); c.size() > 0 && c[0].indexInDevice >= 0)
                (c.size() > 1 ? pairs : singles).add (c[0].indexInDevice);

        for (int first : pairs)
            rows.push_back (std::make_unique<InputRow> (*this, first, true));

        for (int c : singles)
            if (! pairs.contains (c) && ! pairs.contains (c - 1))
                rows.push_back (std::make_unique<InputRow> (*this, c, false));
    }
    else if (page == Page::outputs)
    {
        for (auto d : dm.getWaveOutputDevices())
            if (d->isEnabled())
                rows.push_back (std::make_unique<OutputRow> (*this, *d));
    }
    else if (page == Page::midi)
    {
        for (auto& m : dm.getMidiInDevices())
            if (m->getDeviceType() == te::InputDevice::physicalMidiDevice)
                rows.push_back (std::make_unique<MidiRow> (*this, m));
    }

    for (auto& r : rows)
    {
        // Un clic fuori dalle caselle deve togliere il cursore dal nome, non passarlo a un'altra casella
        r->setWantsKeyboardFocus (true);
        rowHolder.addAndMakeVisible (*r);
    }
}

void AudioSettingsPanel::layoutEdited()
{
    layout.save (engine);

    refreshLater();

    if (onLayoutChanged)
        onLayoutChanged();
}

void AudioSettingsPanel::apply (audiocards::Config c)
{
    if (onBeforeDeviceChange)
        onBeforeDeviceChange();

    const auto result = audiocards::open (engine, c);
    error = result.wasOk() ? juce::String() : result.getErrorMessage();

    if (onStatus)
        onStatus (error.isEmpty() ? juce::String ("Scheda audio pronta") : error);

    if (c.typeName != config.typeName)
        scan();

    refresh();
}

void AudioSettingsPanel::chooseCard (bool input)
{
    // Una scheda collegata adesso deve comparire senza riaprire il pannello
    scan();
    juce::PopupMenu m;
    const auto& list = input ? cards.inputs : cards.outputs;
    const auto& current = input ? config.input : config.output;

    auto choose = [safe = juce::Component::SafePointer<AudioSettingsPanel> (this), input] (const juce::String& device)
    {
        return [safe, input, device]
        {
            if (safe == nullptr)
                return;

            auto c = safe->config;
            const auto old = input ? c.input : c.output;
            (input ? c.input : c.output) = device;

            // Chi usava la stessa scheda per entrare e uscire di solito la vuole cambiare tutta
            auto& other = input ? c.output : c.input;
            const auto& others = input ? safe->cards.outputs : safe->cards.inputs;

            if (device.isNotEmpty() && (other == old || other.isEmpty()))
                for (auto& o : others)
                    if (o.device == device)
                        other = device;

            safe->apply (c);
        };
    };

    for (auto& c : list)
        m.addItem (c.label, true, c.device == current, choose (c.device));

    if (input)
    {
        m.addSeparator();
        m.addItem ("Nessun ingresso", config.output.isNotEmpty(), current.isEmpty(), choose ({}));
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (input ? *inputCard : *outputCard).withMinimumWidth (inputCard->getWidth()));
}

juce::String AudioSettingsPanel::labelFor (const std::vector<audiocards::Choice>& list, const juce::String& device) const
{
    for (auto& c : list)
        if (c.device == device)
            return c.label;

    return device;
}

//==============================================================================
void AudioSettingsPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Non mentre si scrive un nome: la casella sparirebbe sotto le dita
    if (isVisible() && dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr)
        refresh();
}

void AudioSettingsPanel::timerCallback()
{
    for (auto& r : rows)
    {
        if (auto in = dynamic_cast<InputRow*> (r.get()))
            in->refresh();
        else if (auto midi = dynamic_cast<MidiRow*> (r.get()))
            midi->refresh();
    }

    if (page == Page::card)
        repaint (warningArea);
}

juce::Rectangle<int> AudioSettingsPanel::panelArea() const
{
    return getLocalBounds().withSizeKeepingCentre (juce::jmin (panelWidth, getWidth() - 32), juce::jmin (panelHeight, getHeight() - 32));
}

juce::Rectangle<int> AudioSettingsPanel::contentArea() const
{
    return panelArea().withTrimmedLeft (navWidth).reduced (28, 24);
}

void AudioSettingsPanel::resized()
{
    auto side = panelArea().removeFromLeft (navWidth).reduced (12, 20);
    side.removeFromTop (36);

    for (auto& b : nav)
    {
        b->setBounds (side.removeFromTop (52));
        side.removeFromTop (4);
    }

    closeButton.setBounds (side.removeFromBottom (32));
    side.removeFromBottom (8);
    diagnosticsButton.setBounds (side.removeFromBottom (32));

    auto r = contentArea();
    r.removeFromTop (page == Page::card ? 34 : 64);

    if (page == Page::card)
    {
        auto two = [&r] (juce::Component& left, juce::Component& right)
        {
            r.removeFromTop (labelHeight + 4);
            auto line = r.removeFromTop (controlHeight);
            left.setBounds (line.removeFromLeft ((line.getWidth() - 16) / 2));
            right.setBounds (line.withTrimmedLeft (16));
        };

        two (*inputCard, *outputCard);
        warningArea = r.removeFromTop (34);
        delayArea = r.removeFromTop (150);
        buffer.setBounds (delayArea.reduced (18, 0).withY (delayArea.getY() + 66).withHeight (controlHeight));
        r.removeFromTop (20);
        two (rate, mode);
        return;
    }

    if (page == Page::inputs)
        r.removeFromBottom (24);

    viewport.setBounds (r);
    int y = 0;

    for (auto& row : rows)
        y += row->getHeight() + rowGap;

    const int w = r.getWidth() - (y > r.getHeight() + rowGap ? viewport.getScrollBarThickness() + 4 : 0);
    rowHolder.setSize (w, juce::jmax (1, y));
    y = 0;

    for (auto& row : rows)
    {
        row->setBounds (0, y, w, row->getHeight());
        y += row->getHeight() + rowGap;
    }
}

void AudioSettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.45f));

    const auto area = panelArea();
    juce::DropShadow (juce::Colours::black.withAlpha (0.5f), 28, { 0, 10 }).drawForRectangle (g, area);

    juce::Path shape;
    shape.addRoundedRectangle (area.toFloat(), 14.0f);
    g.setColour (colours::panelLight);
    g.fillPath (shape);

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (shape);
        g.setColour (colours::sidebar);
        g.fillRect (area.withWidth (navWidth));
    }

    g.setColour (colours::text);
    g.setFont (fonts::ui (15.0f, fonts::Weight::semibold));
    g.drawText ("Audio e MIDI", area.withWidth (navWidth).withTrimmedLeft (24).withTrimmedTop (18).withHeight (26), juce::Justification::centredLeft);

    auto content = contentArea();

    if (page == Page::inputs)
    {
        drawHeading (g, content, "Ingressi", utf8 ("Dai un nome a ci\xc3\xb2 che hai collegato. Nei menu delle tracce trovi solo gli ingressi accesi."));

        if (rows.empty())
        {
            g.drawText ("Nessun ingresso: scegli da dove entra il suono nella pagina Scheda", viewport.getBounds(), juce::Justification::centredTop);
            return;
        }

        juce::StringArray names;

        for (auto d : engine.getDeviceManager().getWaveInputDevices())
            if (layout.shows (*d))
                names.add (layout.getName (*d));

        g.setColour (colours::textDim);
        g.setFont (fonts::ui (12.0f));
        g.drawFittedText ("Nei menu: " + (names.isEmpty() ? juce::String ("nessun ingresso audio") : names.joinIntoString (", ")),
                          content.removeFromBottom (18), juce::Justification::centredLeft, 1, 0.8f);
        return;
    }

    if (page == Page::outputs)
        return drawHeading (g, content, "Uscite", utf8 ("Scegli da dove esce il Master. Il suono di prova ti dice se \xc3\xa8 quella giusta."));

    if (page == Page::midi)
    {
        drawHeading (g, content, "Tastiere, pedaliere e controller", "Il punto si illumina quando arriva una nota.");

        if (rows.empty())
            g.drawText ("Nessun controller collegato", viewport.getBounds(), juce::Justification::centredTop);

        return;
    }

    drawHeading (g, content.withHeight (24), "Scheda audio", {});
    drawLabel (g, inputCard->getBounds(), inputCard->getName());
    drawLabel (g, outputCard->getBounds(), outputCard->getName());
    drawLabel (g, rate.getBounds(), "Frequenza (kHz)");
    drawLabel (g, mode.getBounds(), "Altri programmi");

    const bool mixed = config.input.isNotEmpty() && config.output.isNotEmpty() && config.input != config.output;
    auto message = error;

    if (const int size = getSuggestedBuffer != nullptr ? getSuggestedBuffer() : 0; message.isEmpty() && size > 0)
    {
        message = "L'audio sta saltando: prova " + juce::String (size) + " campioni"
                    + utf8 (". Il ritardo sale un po', ma il suono \xc3\xa8 pi\xc3\xb9 stabile.");
    }
    else if (message.isEmpty() && mixed)
    {
        message = utf8 ("Entrata e uscita sono su due schede: dal vivo il ritardo pu\xc3\xb2 aumentare.");

        for (auto& card : cards.inputs)
            if (card.device != config.input && config.input.startsWith (card.label + " "))
                message = "Stai usando una parte della scheda: scegli " + card.label + " per avere tutti i suoi ingressi.";
    }

    g.setColour (error.isNotEmpty() ? colours::record : colours::warning);
    g.setFont (fonts::ui (12.0f));
    g.drawFittedText (message,
                      warningArea, juce::Justification::centredLeft, 1, 0.8f);

    const double ms = diagnostics::read (engine.getDeviceManager(), nullptr).roundTripMs();
    const auto colour = ms <= 0.0 ? colours::textDim : ms < 15.0 ? colours::play : ms < 25.0 ? colours::warning : colours::record;
    g.setColour (colours::panel.interpolatedWith (colours::panelLight, 0.35f));
    g.fillRoundedRectangle (delayArea.toFloat(), 10.0f);
    auto r = delayArea.reduced (18, 12);
    auto top = r.removeFromTop (44);
    g.setColour (colour);
    g.setFont (fonts::mono (26.0f));
    g.drawText (ms > 0.0 ? "~" + juce::String (juce::roundToInt (ms)) + " ms" : juce::String ("-"), top.removeFromRight (150), juce::Justification::centredRight);
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (12.5f, fonts::Weight::medium));
    g.drawText ("Ritardo mentre suoni", top.removeFromTop (20), juce::Justification::centredLeft);
    g.setColour (colour);
    g.setFont (fonts::ui (13.0f));
    g.drawText (ms <= 0.0 ? utf8 ("La scheda \xc3\xa8 ferma") : ms < 15.0 ? juce::String ("Va bene per suonare")
                          : ms < 25.0 ? juce::String ("Si comincia a sentire") : juce::String ("Adatto al mixaggio, non a suonare"),
                top, juce::Justification::centredLeft);
    g.setColour (colours::textDim);
    g.setFont (fonts::ui (12.0f));
    g.drawFittedText (utf8 ("Stima. Il numero \xc3\xa8 la grandezza del blocco in campioni: scendi per sentire meno ritardo, sali se il suono gracchia."),
                      delayArea.reduced (18, 0).withTop (buffer.getBottom() + 4).withBottom (delayArea.getBottom() - 6), juce::Justification::centredLeft, 2);

    for (auto& m : modes)
        if (m.typeName == config.typeName)
            g.drawFittedText (m.hint, juce::Rectangle<int> (content.getX(), mode.getBottom() + 10, content.getWidth(), 18), juce::Justification::centredLeft, 1, 0.8f);
}

void AudioSettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! panelArea().contains (e.getPosition()))
        dismiss();
    else
        grabKeyboardFocus();
}

bool AudioSettingsPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
        dismiss();

    return true;   // il pannello e' modale: i tasti non passano sotto
}

} // namespace sonora
