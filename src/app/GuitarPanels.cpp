/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarPanels.h"
#include "Dots.h"
#include "GuitarGear.h"
#include "MidiMapView.h"
#include "Surface.h"
#include "AudioClipEditor.h"
#include "RecordingUI.h"
#include "Settings.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    const juce::Colour guitarColour = gear::amber;

    /** Una scelta della configurazione: si preme, e quella presa ha il contorno acceso. */
    void drawChoice (juce::Graphics& g, juce::Rectangle<int> r, bool over, bool down, bool on)
    {
        surface::raised (g, r.toFloat(), 10.0f, over, down);

        if (on)
            surface::ring (g, r.toFloat().withTrimmedBottom (1.5f), 10.0f, guitarColour);
    }
}

//==============================================================================
GuitarPreferences GuitarPreferences::load (te::Engine& e)
{
    GuitarPreferences p;

    if (auto s = openUiSettings (e))
    {
        p.input = s->getValue ("chitarraIngresso");
        p.sound = s->getValue ("chitarraSuono");
        p.headphones = s->getBoolValue ("chitarraCuffie");
        p.ready = s->getBoolValue ("chitarraPronta");
    }

    return p;
}

void GuitarPreferences::save (te::Engine& e) const
{
    if (auto s = openUiSettings (e))
    {
        s->setValue ("chitarraIngresso", input);
        s->setValue ("chitarraSuono", sound);
        s->setValue ("chitarraCuffie", headphones);
        s->setValue ("chitarraPronta", ready);
        s->saveIfNeeded();
    }
}

//==============================================================================
void InputLevel::connect (te::WaveInputDevice* d)
{
    // Cambiando scheda il motore distrugge gli ingressi: a quello di prima non si parla piu'
    if (device != nullptr)
    {
        const auto alive = engine.getDeviceManager().getWaveInputDevices();

        if (std::find (alive.begin(), alive.end(), device) != alive.end())
            device->levelMeasurer.removeClient (client);
    }

    device = d;
    level = highest = -100.0f;

    if (device != nullptr)
        device->levelMeasurer.addClient (client);
}

float InputLevel::update()
{
    float now = -100.0f;

    if (device != nullptr)
        for (int c = 0; c < juce::jmin (2, (int) device->getChannels().size()); ++c)
            now = juce::jmax (now, client.getAndClearAudioLevel (c).dB);

    level = juce::jmax (now, level - 1.6f, -100.0f);

    if (const auto time = juce::Time::getMillisecondCounter(); level >= highest || time - highestTime > 2000)
    {
        highest = level;
        highestTime = time;
    }

    return level;
}

//==============================================================================
PresetDisplay::PresetDisplay() : juce::Button ("Preset")
{
    setTooltip ("Il preset in uso. Clic per sceglierne un altro");
}

void PresetDisplay::set (const juce::String& newName, bool newModified)
{
    if (name == newName && modified == newModified)
        return;

    name = newName;
    modified = newModified;
    setTooltip (juce::String ("Il preset in uso") + (modified ? ", modificato" : "") + ". Clic per sceglierne un altro");
    repaint();
}

void PresetDisplay::paintButton (juce::Graphics& g, bool over, bool)
{
    auto r = getLocalBounds();
    surface::display (g, r.toFloat(), 8.0f);

    if (over)
    {
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
    }

    const auto shown = name.isEmpty() ? juce::String ("Senza nome") : name;
    r.reduce (juce::jmin (12, juce::jmax (6, (r.getWidth() - (int) dots::textWidth (shown, 2.0f)) / 2)), 0);

    // La freccia del menu cede il posto al nome, se no lo taglierebbe
    if (dots::textWidth (shown, 2.0f) <= (float) (r.getWidth() - 19) || dots::textWidth (shown, 2.0f) > (float) r.getWidth())
    {
        icons::draw (g, icons::chevron (0), r.removeFromRight (11).withSizeKeepingCentre (11, 11).toFloat(), colours::displayDim);
        r.removeFromRight (8);
    }

    const auto small = fonts::ui (11.0f);

    // Grande se ci sta, altrimenti prima di tagliare il nome si stringe
    const float pitch = getHeight() >= 40 && dots::textWidth (shown, 3.0f) <= (float) r.getWidth() - (modified ? 78.0f : 0.0f) ? 3.0f : 2.0f;

    if (modified && (float) (r.getWidth() - 78) < dots::textWidth (shown, pitch))
    {
        // Il nome conta di piu': se non c'e' posto per la parola resta la spia
        surface::led (g, r.removeFromRight (8).toFloat().getCentre(), 7.0f, theme::lit (colours::warning), true);
        r.removeFromRight (6);
    }
    else if (modified)
    {
        g.setFont (small);
        g.setColour (theme::lit (colours::warning));
        g.drawText ("modificato", r.removeFromRight ((int) juce::GlyphArrangement::getStringWidth (small, "modificato") + 2), juce::Justification::centredRight);
        r.removeFromRight (8);
    }

    dots::text (g, dots::fit (shown, pitch, (float) r.getWidth()), r.toFloat(), pitch, colours::displayWarm, juce::Justification::centredLeft, juce::Colour());
}

//==============================================================================
TunerStrip::TunerStrip()
{
    setTooltip ("Accordatore: suona una corda alla volta. Verde entro 5 cent. Clic: muto e accorda");
}

void TunerStrip::refresh (te::AudioTrack* t)
{
    auto device = t != nullptr ? guitar::getTuner (*t) : nullptr;

    if (device == nullptr)
    {
        if (std::exchange (present, false))
        {
            reading = {};
            repaint();
        }

        return;
    }

    const bool changed = std::exchange (muted, device->isMuted()) != device->isMuted();

    if (reading.update (*device) || changed || ! std::exchange (present, true))
        repaint();
}

void TunerStrip::mouseUp (const juce::MouseEvent& e)
{
    if (onToggleMute && e.mouseWasClicked() && ! e.mods.isPopupMenu())
        onToggleMute();
}

void TunerStrip::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    surface::display (g, bounds, large ? 12.0f : 9.0f);
    auto r = getLocalBounds().reduced (large ? 20 : 13, 0);

    if (muted)
    {
        const auto c = theme::lit (colours::warning);
        surface::ring (g, bounds, large ? 12.0f : 9.0f, c);
        const auto font = fonts::ui (large ? 16.0f : 11.5f, fonts::Weight::semibold);
        g.setColour (c);
        g.setFont (font);
        g.drawText ("Muto", r.removeFromRight (large ? 50 : 32), juce::Justification::centredRight);
        r.removeFromRight (8);
    }

    const auto& note = reading.note;
    const bool inTune = note && std::abs (note->cents) <= 5.0f;
    const float alpha = reading.faded ? 0.5f : 1.0f;
    const auto digits = (note ? colours::displayWarm : colours::displayDim).withMultipliedAlpha (alpha);
    const auto main = (inTune ? theme::lit (colours::play) : digits).withMultipliedAlpha (inTune ? alpha : 1.0f);
    const float pitch = large ? 7.0f : 3.0f;

    if (! reading.running)
    {
        g.setColour (colours::displayDim);
        g.setFont (fonts::ui (large ? 16.0f : 12.0f));
        g.drawText (juce::String::fromUTF8 ("Accendi Ascolto per accordare"), r, juce::Justification::centred);
        return;
    }

    // Nota e ottava: due caratteri, tre con il diesis
    const auto name = r.removeFromLeft (juce::roundToInt (pitch * 18.0f)).toFloat();
    dots::text (g, note ? TunerReading::nameOf (*note) + juce::String (TunerReading::octaveOf (*note)) : juce::String ("--"), name, pitch, digits,
                juce::Justification::centredLeft, juce::Colour());

    const int c = note ? juce::roundToInt (note->cents) : 0;
    const float small = large ? 4.0f : 2.0f;
    dots::text (g, note ? (c > 0 ? "+" : "") + juce::String (c) : juce::String(), r.removeFromRight (juce::roundToInt (small * 19.0f)).toFloat(), small,
                digits, juce::Justification::centredRight, juce::Colour());

    // Da -50 a +50 cent: tre file di puntini, piu' alte a meta' e agli estremi
    const auto scale = r.toFloat().reduced (large ? 14.0f : 8.0f, large ? 12.0f : 5.0f);
    dots::Grid grid (g, scale, large ? 9.0f : 5.0f, 0.66f);
    const int last = grid.columns % 2 == 0 ? grid.columns - 2 : grid.columns - 1, centre = last / 2, middle = grid.rows / 2;

    if (last < 8 || grid.rows < 3)
        return;

    const auto tall = [&] (int column, int half) { grid.add (column, juce::jmax (0, middle - half), 1, juce::jmin (grid.rows, half * 2 + 1)); };

    for (int i = 0; i <= last; ++i)
        tall (i, i == centre ? middle : i % juce::jmax (1, centre / 2) == 0 ? juce::jmin (2, middle) : 1);

    grid.fill (colours::dotOff.brighter (0.15f));
    tall (centre, middle);
    grid.fill (theme::lit (colours::play).withAlpha (0.5f));

    if (note)
    {
        const int at = juce::jlimit (0, last, juce::roundToInt (juce::jmap (juce::jlimit (-50.0f, 50.0f, note->cents), -50.0f, 50.0f, 0.0f, (float) last)));
        tall (at, middle);

        if (at != centre)
            tall (at + (at < centre ? 1 : -1), 1);

        grid.fill (main);
    }
}

//==============================================================================
class GuitarSetup::InputRow final : public juce::Button
{
public:
    InputRow (te::Engine& e, const recording::InputChoice& c, te::WaveInputDevice* d)
        : juce::Button (c.name), choice (c), level (e), stereo (d != nullptr && d->getChannels().size() > 1)
    {
        level.connect (d);
        setTooltip ("Usa questo ingresso per la chitarra");
    }

    void refresh()
    {
        level.update();
        repaint();
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds();
        const bool on = getToggleState();
        drawChoice (g, r, over, down, on);

        r.reduce (16, 0);
        auto dot = r.removeFromLeft (16).withSizeKeepingCentre (15, 15).toFloat();
        g.setColour (on ? theme::readable (guitarColour) : colours::textDim);
        g.drawEllipse (dot.reduced (1.0f), on ? 4.0f : 1.5f);
        r.removeFromLeft (14);

        auto state = r.removeFromRight (100);
        const bool found = level.getHighest() > guitarlevel::low;
        g.setColour (found ? theme::readable (colours::play) : colours::textMid);
        g.setFont (fonts::ui (12.0f));
        g.drawText (found ? "Segnale trovato" : level.getHighest() > guitarlevel::silent ? "Appena udibile" : "Silenzio",
                    state, juce::Justification::centredRight);
        r.removeFromRight (12);

        const int barWidth = juce::jmin (150, r.getWidth() * 2 / 5);
        dots::Grid bar (g, r.removeFromRight (barWidth).withSizeKeepingCentre (barWidth, 10).toFloat(), 5.0f);
        const int lit = juce::roundToInt ((float) bar.columns * juce::jlimit (0.0f, 1.0f, (level.getLevel() + 60.0f) / 60.0f));
        bar.addAll();
        bar.fill (colours::ledOff);
        bar.add (0, 0, lit, bar.rows);
        bar.fill (theme::lit (colours::play));
        r.removeFromRight (12);

        g.setColour (colours::text);
        g.setFont (fonts::ui (14.0f));
        g.drawText (recordingui::nameWithNumber (choice), r, juce::Justification::centredLeft, true);
    }

    recording::InputChoice choice;
    InputLevel level;
    const bool stereo;
};

class GuitarSetup::SoundCard final : public juce::Button
{
public:
    SoundCard (const juce::String& soundName, const juce::String& soundDescription) : juce::Button (soundName), description (soundDescription) {}

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds();
        const bool on = getToggleState();
        drawChoice (g, r, over, down, on);

        const int lines = r.getHeight() >= 78 ? 2 : 1;
        r = r.reduced (16, 0).withSizeKeepingCentre (r.getWidth() - 32, lines == 2 ? 58 : 42);
        g.setColour (colours::text);
        g.setFont (fonts::ui (14.0f, fonts::Weight::medium));
        g.drawText (getName(), r.removeFromTop (22), juce::Justification::centredLeft, true);
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.0f));
        g.drawFittedText (description, r, juce::Justification::centredLeft, lines, 1.0f);
    }

private:
    juce::String description;
};

//==============================================================================
GuitarSetup::GuitarSetup (te::Engine& e) : engine (e), level (e)
{
    viewport.setViewedComponent (&rowHolder, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    const std::pair<const char*, const char*> cards[] = { { "Pulito trasparente", "Arpeggi, accordi aperti" }, { "Blues al limite", "Si sporca se pesti" },
                                                          { "Metal compatto", "Ritmiche strette" }, { "Acustica diretta", "Senza ampli" } };

    for (auto& [name, text] : cards)
    {
        auto card = std::make_unique<SoundCard> (name, text);
        card->onClick = [this, name = juce::String (name)]
        {
            choice.sound = name;

            for (auto& s : sounds)
                s->setToggleState (s->getName() == name, juce::dontSendNotification);
        };
        addAndMakeVisible (*card);
        sounds.push_back (std::move (card));
    }

    trim.setTooltip ("Trim: regola il livello prima di tutto, anche della registrazione. Doppio clic per 0 dB");
    trim.getProperties().set (bipolarKnob, true);
    trim.onValueChange = [this]
    {
        if (auto d = level.getDevice())
            d->setInputGainDb (juce::exactlyEqual (trim.getValue(), 0.5) ? 0.0f : (float) juce::jmap (trim.getValue(), -24.0, 24.0));

        repaint (levelCard);
    };
    trim.onReset = [this] { trim.setValue (0.5, juce::sendNotificationSync); };
    addAndMakeVisible (trim);

    settingsButton.setBaseColour (colours::panelLight);
    settingsButton.onClick = [this] { if (onShowAudioSettings) onShowAudioSettings(); };
    addAndMakeVisible (settingsButton);

    headphones = std::make_unique<SoundCard> ("Cuffie", "L'ascolto parte al volume normale. Nessun rischio di fischi.");
    speakers = std::make_unique<SoundCard> ("Casse", "L'ascolto parte basso. Alzalo piano: se fischia, abbassa.");
    headphones->onClick = [this] { chooseListening (true); };
    speakers->onClick = [this] { chooseListening (false); };
    addAndMakeVisible (*headphones);
    addAndMakeVisible (*speakers);

    playButton.setOnColours (colours::accent, colours::ink);
    playButton.setToggleState (true, juce::dontSendNotification);
    playButton.onClick = [this]
    {
        if (! hasInput())
        {
            if (onShowAudioSettings)
                onShowAudioSettings();

            return;
        }

        choice.ready = true;

        if (onPlay)
            onPlay (choice);
    };
    addAndMakeVisible (playButton);

    exploreButton.setBaseColour (colours::panelLight);
    exploreButton.setTooltip ("Apre Guitar Studio per provare preset, ampli ed effetti. L'ingresso si sceglie quando vuoi");
    exploreButton.onClick = [this]
    {
        if (onExplore)
            onExplore (choice);
    };
    addChildComponent (exploreButton);
}

GuitarSetup::~GuitarSetup() = default;

void GuitarSetup::setEdit (te::Edit* e)
{
    edit = e;
    rows.clear();
    level.connect (nullptr);
}

void GuitarSetup::begin (const GuitarPreferences& p)
{
    choice = p;
    chosenByHand = p.input.isNotEmpty();
    peak = -100.0f;

    if (std::none_of (sounds.begin(), sounds.end(), [&p] (auto& s) { return s->getName() == p.sound; }))
        choice.sound = sounds.front()->getName();

    for (auto& s : sounds)
        s->setToggleState (s->getName() == choice.sound, juce::dontSendNotification);

    chooseListening (choice.headphones);
    rows.clear();
    level.connect (nullptr);
    trim.setEnabled (false);
    trim.setValue (0.5, juce::dontSendNotification);
    updateInputs();
    resized();
    repaint();
}

void GuitarSetup::chooseListening (bool withHeadphones)
{
    choice.headphones = withHeadphones;
    headphones->setToggleState (withHeadphones, juce::dontSendNotification);
    speakers->setToggleState (! withHeadphones, juce::dontSendNotification);
    repaint (messageArea);
}

void GuitarSetup::updateInputs()
{
    if (edit == nullptr)
        return;

    std::vector<std::pair<recording::InputChoice, te::WaveInputDevice*>> inputs;

    for (auto& c : recording::getInputChoices (*edit))
        if (auto d = recording::findAudioInput (engine, c.id))
            inputs.push_back ({ c, d });

    // Prima i singoli: una chitarra occupa un ingresso solo
    std::stable_sort (inputs.begin(), inputs.end(), [] (auto& a, auto& b) { return a.second->getChannels().size() < b.second->getChannels().size(); });

    const bool same = std::equal (rows.begin(), rows.end(), inputs.begin(), inputs.end(), [] (auto& row, auto& input)
    {
        return row->choice.id == input.first.id && row->choice.name == input.first.name && row->level.getDevice() == input.second;
    });

    if (same)
        return;

    rows.clear();
    level.connect (nullptr);

    for (auto& [c, d] : inputs)
    {
        auto row = std::make_unique<InputRow> (engine, c, d);
        row->onClick = [this, id = c.id] { choose (id, true); };
        rowHolder.addAndMakeVisible (*row);
        rows.push_back (std::move (row));
    }

    // Senza ingressi la scelta di prima resta: la scheda puo' essere solo staccata
    if (rows.empty())
    {
        trim.setEnabled (false);
        trim.setValue (0.5, juce::dontSendNotification);
        peak = -100.0f;
        resized();
        repaint();
        return;
    }

    // Le scelte salvate prima portano il nome della porta
    if (auto d = recording::findAudioInput (engine, choice.input))
        choice.input = recording::getAudioInputID (*d);

    const bool known = std::any_of (rows.begin(), rows.end(), [this] (auto& r) { return r->choice.id == choice.input; });
    choose (known ? choice.input : rows.front()->choice.id, known && chosenByHand);
    resized();
    repaint();
}

void GuitarSetup::choose (const juce::String& inputID, bool byHand)
{
    chosenByHand = byHand;
    choice.input = inputID;
    level.connect (nullptr);

    for (auto& r : rows)
    {
        r->setToggleState (r->choice.id == inputID, juce::dontSendNotification);

        if (r->choice.id == inputID)
            level.connect (r->level.getDevice());
    }

    peak = -100.0f;
    trim.setEnabled (level.getDevice() != nullptr);

    if (auto d = level.getDevice())
        trim.setValue (juce::jmap ((double) d->getInputGainDb(), -24.0, 24.0, 0.0, 1.0), juce::dontSendNotification);

    repaint();
}

void GuitarSetup::refresh()
{
    if (++ticks % 15 == 0)
        updateInputs();

    for (auto& r : rows)
        r->refresh();

    // Finche' non si sceglie a mano, vince il primo ingresso singolo su cui si suona
    if (! chosenByHand)
        for (auto& r : rows)
            if (! r->stereo && r->level.getHighest() > guitarlevel::low)
            {
                if (r->choice.id != choice.input)
                    choose (r->choice.id, false);

                break;
            }

    level.update();
    peak = juce::jmax (peak - 0.25f, level.getLevel());
    repaint (levelCard);
}

void GuitarSetup::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    auto r = heading;
    g.setColour (colours::text);
    g.setFont (fonts::ui (28.0f, fonts::Weight::semibold));
    g.drawText (hasInput() ? "Collega la chitarra" : "Manca un ingresso audio", r.removeFromTop (38), juce::Justification::centredLeft);
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (14.0f));
    g.drawText (hasInput() ? "Quattro scelte e suoni. Ondaria le ricorda per i prossimi progetti."
                           : juce::String::fromUTF8 ("Configura la scheda per suonare. Intanto puoi scegliere un suono ed esplorare ampli ed effetti."),
                r, juce::Justification::topLeft, true);

    const auto step = [&g] (juce::Rectangle<int> card, int number, const juce::String& text, bool usable = true)
    {
        surface::panel (g, card.toFloat(), 12.0f);
        auto t = card.reduced (20, 18).removeFromTop (28);
        auto circle = t.removeFromLeft (26).withSizeKeepingCentre (26, 26);
        surface::well (g, circle.toFloat(), 13.0f);
        g.setColour (usable ? colours::text : colours::textDim);
        g.setFont (fonts::mono (12.0f));
        g.drawText (juce::String (number), circle, juce::Justification::centred);
        g.setFont (fonts::ui (16.0f, fonts::Weight::semibold));
        g.drawText (text, t.withTrimmedLeft (10), juce::Justification::centredLeft, true);
    };

    step (inputCard, 1, hasInput() ? "Suona una corda: quale ingresso si muove?" : "Ingresso della chitarra");
    step (levelCard, 2, "Suona forte e regola il livello", hasInput());
    step (soundCard, 3, "Scegli da dove partire");
    step (listenCard, 4, "Da dove ascolti?");

    if (! hasInput())
    {
        const auto area = viewport.getBounds();
        surface::stripes (g, area.toFloat(), 8.0f);
        g.setColour (colours::panel);
        auto text = area.reduced (20, 8).withSizeKeepingCentre (juce::jmin (380, area.getWidth() - 40), juce::jmin (64, area.getHeight()));
        g.fillRoundedRectangle (text.expanded (12, 6).toFloat(), 8.0f);
        g.setColour (colours::text);
        g.setFont (fonts::ui (14.0f, fonts::Weight::medium));
        g.drawText ("Nessun ingresso attivo", text.removeFromTop (24), juce::Justification::centred, true);
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.0f));
        g.drawFittedText ("Collega la scheda e premi Configura audio: gli ingressi compaiono qui da soli.", text, juce::Justification::centredTop, 2, 0.95f);
    }

    // Livello a puntini: le zone si vedono anche a corda ferma
    const auto bar = barArea.toFloat().reduced (8.0f, 0.0f);
    const auto proportionFor = [] (float db) { return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
    const auto xFor = [bar, proportionFor] (float db) { return bar.getX() + bar.getWidth() * proportionFor (db); };
    const float good = -18.0f;
    surface::display (g, barArea.toFloat(), 6.0f);
    dots::Grid grid (g, bar, 6.0f);
    const auto columnFor = [&grid, proportionFor] (float db) { return juce::roundToInt ((float) grid.columns * proportionFor (db)); };
    const std::pair<int, juce::Colour> zones[] = { { columnFor (good), colours::displayDim }, { columnFor (guitarlevel::high), theme::lit (colours::play) },
                                                   { grid.columns, theme::lit (colours::record) } };
    const int litColumns = columnFor (level.getLevel());
    int from = 0;

    for (auto& [to, colour] : zones)
    {
        grid.add (from, 0, to - from, grid.rows);
        grid.fill (hasInput() ? colour.withAlpha (0.28f) : colours::dotOff);
        grid.add (from, 0, juce::jmin (to, litColumns) - from, grid.rows);
        grid.fill (colour);
        from = to;
    }

    if (peak > -59.0f)
    {
        grid.add (juce::jmin (columnFor (peak), grid.columns - 1), 0, 1, grid.rows);
        grid.fill (colours::displayText);
    }

    g.setFont (fonts::ui (12.0f));
    const auto labels = barArea.translated (0, barArea.getHeight() + 4).withHeight (18);
    g.setColour (colours::textMid);
    g.drawText ("Basso", labels, juce::Justification::centredLeft);
    g.setColour (hasInput() ? theme::readable (colours::play) : colours::textMid);
    g.drawText ("Giusto", labels.withLeft ((int) xFor (good)), juce::Justification::centredLeft);
    g.setColour (hasInput() ? theme::readable (colours::record) : colours::textMid);
    g.drawText ("Troppo", labels.withLeft ((int) xFor (guitarlevel::high)).withWidth (60), juce::Justification::centredLeft);

    auto label = trimLabel;
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (13.0f));
    g.drawText ("Trim", label.removeFromTop (18), juce::Justification::centred);
    g.setColour (colours::text);
    g.setFont (fonts::mono (12.0f));
    const double db = juce::jmap (trim.getValue(), -24.0, 24.0);
    g.drawText (! hasInput() ? juce::String ("--") : (db > 0.04 ? "+" : "") + juce::String (std::abs (db) < 0.05 ? 0.0 : db, 1) + " dB", label, juce::Justification::centredTop);

    g.setColour (colours::textMid);
    g.setFont (fonts::ui (12.0f));
    g.drawFittedText (! hasInput() ? juce::String::fromUTF8 ("Il livello si misura quando c'\xc3\xa8 un ingresso.")
                                   : juce::String::fromUTF8 ("Prima usa il guadagno della scheda audio, poi il trim. Se la spia CLIP si accende sulla scheda, qui non si pu\xc3\xb2 rimediare."),
                      adviceArea, juce::Justification::bottomLeft, 3, 1.0f);

    g.setColour (colours::textMid);
    g.setFont (fonts::ui (13.0f));
    g.drawText (! hasInput() ? juce::String() : choice.headphones ? "Sentirai la chitarra in cuffia appena premi Suona." : "Sentirai la chitarra a volume basso appena premi Suona.",
                messageArea, juce::Justification::centredRight, true);
}

void GuitarSetup::resized()
{
    auto r = getLocalBounds().reduced (16, 12);
    r = r.withSizeKeepingCentre (juce::jmin (1080, r.getWidth()), juce::jmin (620, r.getHeight()));
    constexpr int space = 16;

    heading = r.removeFromTop (juce::jmin (76, r.getHeight() / 8));
    auto bottom = r.removeFromBottom (60);
    r.removeFromBottom (space);
    auto lower = r.removeFromBottom ((r.getHeight() - space) / 2);
    r.removeFromBottom (space);
    soundCard = lower.removeFromLeft ((lower.getWidth() - space) / 2);
    lower.removeFromLeft (space);
    listenCard = lower;
    inputCard = r.removeFromLeft ((r.getWidth() - space) / 2);
    r.removeFromLeft (space);
    levelCard = r;

    auto in = inputCard.reduced (20, 18);
    auto title = in.removeFromTop (28);
    in.removeFromTop (12);
    juce::ignoreUnused (title);

    // Senza ingressi "Configura audio" e' gia' il pulsante principale
    settingsButton.setVisible (hasInput());

    if (hasInput())
    {
        settingsButton.setBounds (in.removeFromBottom (30).removeFromLeft (160));
        in.removeFromBottom (10);
    }

    viewport.setBounds (in);
    constexpr int rowHeight = 50;
    const int total = (int) rows.size() * (rowHeight + 8) - 8;
    rowHolder.setSize (juce::jmax (0, in.getWidth() - (total > in.getHeight() ? viewport.getScrollBarThickness() + 4 : 0)), juce::jmax (0, total));

    for (int i = 0; i < (int) rows.size(); ++i)
        rows[(size_t) i]->setBounds (0, i * (rowHeight + 8), rowHolder.getWidth(), rowHeight);

    auto lv = levelCard.reduced (20, 18);
    lv.removeFromTop (40);
    auto knob = lv.removeFromRight (100).withTrimmedBottom (juce::jmax (0, lv.getHeight() - 130));
    lv.removeFromRight (20);
    trimLabel = knob.removeFromBottom (40);
    trim.setBounds (knob.withSizeKeepingCentre (juce::jmin (76, knob.getHeight()), juce::jmin (76, knob.getHeight())));
    adviceArea = lv.removeFromBottom (juce::jmin (54, lv.getHeight() / 3));
    barArea = lv.withHeight (26).translated (0, juce::jmin (28, juce::jmax (0, (lv.getHeight() - 50) / 2)));

    const auto inside = [] (juce::Rectangle<int> card)
    {
        auto c = card.reduced (20, 18);
        c.removeFromTop (28 + 10);
        return c;
    };

    auto sc = inside (soundCard);
    const int w = (sc.getWidth() - 10) / 2, h = (sc.getHeight() - 10) / 2;

    for (int i = 0; i < (int) sounds.size(); ++i)
        sounds[(size_t) i]->setBounds (sc.getX() + (i % 2) * (w + 10), sc.getY() + (i / 2) * (h + 10), w, h);

    auto lc = inside (listenCard);
    headphones->setBounds (lc.removeFromLeft ((lc.getWidth() - 10) / 2));
    lc.removeFromLeft (10);
    speakers->setBounds (lc);

    auto buttons = bottom.withSizeKeepingCentre (bottom.getWidth(), 48);
    playButton.setButtonText (hasInput() ? "Suona" : "Configura audio");
    playButton.setBounds (buttons.removeFromRight (hasInput() ? 120 : 160));
    buttons.removeFromRight (space);
    exploreButton.setVisible (! hasInput());

    if (! hasInput())
        exploreButton.setBounds (buttons.removeFromRight (juce::jmin (180, buttons.getWidth())));

    messageArea = buttons;
}

//==============================================================================
class VariantStrip::Letter final : public juce::Button
{
public:
    explicit Letter (int i) : juce::Button (juce::String::charToString ((juce::juce_wchar) ('A' + i))), index (i) {}

    void set (bool isFilled, const juce::String& sound)
    {
        setTooltip (getToggleState() ? "Variante " + getName() + ", in uso: " + sound + ". Le modifiche restano a lei"
                    : isFilled       ? "Variante " + getName() + ": " + sound + " (tasto " + juce::String (index + 1) + ", clic destro per svuotarla)"
                                     : "Variante " + getName() + ", vuota: un clic ci copia il suono di adesso, poi lo cambi (tasto " + juce::String (index + 1) + ")");

        if (std::exchange (filled, isFilled) != isFilled)
            repaint();
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat();
        const bool on = getToggleState();

        if (on || over)
            surface::raised (g, r, 5.0f, over, down, on ? gear::amber : juce::Colour());

        g.setColour (on ? theme::textOn (gear::amber) : filled ? colours::text : colours::textDim);
        g.setFont (fonts::ui (13.0f, on || filled ? fonts::Weight::semibold : fonts::Weight::regular));
        g.drawText (getName(), r, juce::Justification::centred, false);

        // Quelle con un suono dentro hanno la spia
        if (filled && ! on)
        {
            g.setColour (theme::readable (gear::amber));
            g.fillEllipse (juce::Rectangle<float> (3.5f, 3.5f).withCentre ({ r.getCentreX(), r.getBottom() - 5.0f }));
        }
    }

    void clicked (const juce::ModifierKeys& mods) override      { onPressed (mods.isPopupMenu()); }

    std::function<void (bool menu)> onPressed;
    const int index;
    bool filled = false;
};

VariantStrip::VariantStrip()
{
    for (int i = 0; i < guitar::numVariants; ++i)
    {
        auto b = std::make_unique<Letter> (i);
        b->onPressed = [this, i] (bool menu)
        {
            if (auto& action = menu ? onCleared : onChosen)
                action (i);
        };
        midiui::mark (*b, midimap::targets::command ("variant" + juce::String (i + 1)));
        addAndMakeVisible (*b);
        letters.push_back (std::move (b));
    }
}

VariantStrip::~VariantStrip() = default;

void VariantStrip::refresh (te::AudioTrack* t)
{
    if (t == nullptr)
        return;

    const int current = guitar::getVariant (*t);

    for (auto& l : letters)
    {
        l->setToggleState (l->index == current, juce::dontSendNotification);
        l->set (guitar::hasVariant (*t, l->index), guitar::getVariantSound (*t, l->index));
    }
}

juce::Rectangle<int> VariantStrip::well() const
{
    return getLocalBounds().removeFromRight (juce::jmin (getWidth(), 138));
}

void VariantStrip::paint (juce::Graphics& g)
{
    surface::well (g, well().toFloat(), 8.0f);

    if (const auto label = getLocalBounds().withRight (well().getX() - 8); label.getWidth() > 48)
    {
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.0f));
        g.drawText ("Varianti", label, juce::Justification::centredRight, false);
    }
}

void VariantStrip::resized()
{
    auto r = well().reduced (3);

    for (int i = 0; i < (int) letters.size(); ++i)
        letters[(size_t) i]->setBounds (r.removeFromLeft (r.getWidth() / ((int) letters.size() - i)));
}

//==============================================================================
class GuitarRecordBar::RecordButton final : public juce::Button
{
public:
    RecordButton() : juce::Button ("Registra") {}

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds();

        if (isEnabled())
        {
            surface::raised (g, r.toFloat(), (float) r.getHeight() * 0.5f, over, down, colours::record);
            g.setColour (theme::textOn (colours::record));
        }
        else
        {
            g.setColour (colours::outline);
            g.drawRoundedRectangle (r.toFloat().reduced (1.0f), (float) r.getHeight() * 0.5f - 1.0f, 1.0f);
            g.setColour (colours::textDim);
        }

        const juce::String label = getToggleState() ? "Ferma" : "Registra";
        const auto font = fonts::ui (13.0f, fonts::Weight::semibold);
        const int w = (int) juce::GlyphArrangement::getStringWidth (font, label) + 4;
        auto c = r.withSizeKeepingCentre (w + 19, r.getHeight());
        const auto symbol = c.removeFromLeft (11).withSizeKeepingCentre (10, 10).toFloat();

        if (getToggleState())
            g.fillRoundedRectangle (symbol, 2.5f);
        else
            g.fillEllipse (symbol);

        g.setFont (font);
        g.drawText (label, c.withTrimmedLeft (8), juce::Justification::centredLeft, false);
    }
};

/** L'onda di una traccia: la presa in corso, o quella scelta. Un clic porta li' la testina. */
class GuitarRecordBar::Lane final : public juce::Component,
                                    public juce::SettableTooltipClient
{
public:
    Lane()          { setTooltip ("Clic per ripartire da quel punto"); }

    void set (te::AudioTrack* t, recording::Recorder* r)
    {
        track = t;
        recorder = r;

        if (t == nullptr)
        {
            clip = {};
            thumbnail.reset();
        }
    }

    void setUsed (bool b)
    {
        if (std::exchange (used, b) != b)
            repaint();
    }

    /** Una scritta in fondo alla corsia: il preset con cui la presa e' stata rifatta. */
    void setCaption (const juce::String& s)
    {
        if (caption != s)
        {
            caption = s;
            repaint();
        }
    }

    void refresh (te::EditItemID wanted)
    {
        const bool live = track != nullptr && recorder != nullptr && recorder->getLiveTake (*track) != nullptr;

        if (live)
            wanted = {};

        if (wanted != clip)
        {
            clip = wanted;
            auto w = getClip();
            thumbnail = w != nullptr ? std::make_unique<te::SmartThumbnail> (w->edit.engine, te::AudioFile (w->edit.engine, w->getOriginalFile()), *this, &w->edit) : nullptr;
            repaint();
        }

        const int column = playedColumn();

        if (live || std::exchange (wasLive, live) != live || std::exchange (shownColumn, column) != column)
            repaint();

        wasLive = live;
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        surface::display (g, area, 5.0f);
        const auto wave = area.reduced (5.0f, 3.0f);
        const auto colour = track != nullptr ? theme::lit (track->getColour()).withMultipliedAlpha (used ? 1.0f : 0.4f) : colours::dotOff;

        if (auto take = track != nullptr && recorder != nullptr ? recorder->getLiveTake (*track) : nullptr; take != nullptr && take->audio != nullptr)
        {
            // La finestra raddoppia ogni volta che la presa la riempie
            const double length = juce::jmax (0.0, (track->edit.getTransport().getPosition() - take->start).inSeconds());
            double window = 10.0;

            while (length > window)
                window *= 2.0;

            surface::wave (g, wave, colour, [&] (float x0, float x1)
            {
                return (double) x0 * window < length ? peakOf (*take->audio->thumb, (double) x0 * window, juce::jmin (length, (double) x1 * window)) : 0.0f;
            }, (float) (length / window));
            g.setColour (theme::lit (colours::record));
            g.fillRect (wave.getX() + wave.getWidth() * (float) (length / window), area.getY() + 2.0f, 1.5f, area.getHeight() - 4.0f);
            return;
        }

        auto c = thumbnail != nullptr ? getClip() : nullptr;

        if (c == nullptr || thumbnail->getTotalLength() <= 0.0)
        {
            if (used)
            {
                g.setColour (colours::displayDim);
                g.setFont (fonts::ui (11.5f));
                g.drawText (emptyText, wave, juce::Justification::centred, true);
            }

            return;
        }

        const double length = c->getPosition().getLength().inSeconds(), ratio = c->getSpeedRatio(), offset = c->getPosition().getOffset().inSeconds();
        const auto level = [&] (double x0, double x1) { return peakOf (*thumbnail, (offset + x0 * length) * ratio, (offset + x1 * length) * ratio); };

        // Una chitarra pulita e' piano: si riempie comunque il display
        const float gain = 0.95f / juce::jmax (0.08f, level (0.0, 1.0));
        const int column = playedColumn();
        surface::wave (g, wave, colour, [&] (float x0, float x1) { return juce::jmin (1.0f, level (x0, x1) * gain); },
                    column < 0 ? 1.0f : (float) column * pitch / wave.getWidth());

        if (caption.isNotEmpty())
        {
            const auto font = fonts::ui (11.0f, fonts::Weight::medium);
            const auto box = area.withLeft (area.getRight() - juce::GlyphArrangement::getStringWidth (font, caption) - 16.0f).reduced (3.0f, juce::jmax (1.0f, area.getHeight() * 0.5f - 9.0f));
            g.setColour (colours::display.withAlpha (0.9f));
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (colours::displayText);
            g.setFont (font);
            g.drawText (caption, box, juce::Justification::centred, false);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (auto c = getClip(); c != nullptr && ! wasLive)
        {
            const auto wave = getLocalBounds().toFloat().reduced (5.0f, 3.0f);
            const auto position = c->getPosition();
            c->edit.getTransport().setPosition (position.getStart() + position.getLength() * juce::jlimit (0.0, 1.0, (double) ((e.position.x - wave.getX()) / wave.getWidth())));
        }
    }

    void setEmptyText (const juce::String& t)
    {
        if (std::exchange (emptyText, t) != t)
            repaint();
    }

private:
    juce::String emptyText;

public:

private:
    static constexpr float pitch = 3.0f;

    template <typename Thumbnail>
    static float peakOf (Thumbnail& t, double from, double to)
    {
        float peak = 0.0f;

        for (int channel = 0; channel < juce::jmin (2, t.getNumChannels()); ++channel)
        {
            float low = 0.0f, high = 0.0f;
            t.getApproximateMinMax (from, to, channel, low, high);
            peak = juce::jmax (peak, -low, high);
        }

        return peak;
    }

    te::WaveAudioClip* getClip() const
    {
        return track != nullptr && clip.isValid() ? dynamic_cast<te::WaveAudioClip*> (te::findClipForID (track->edit, clip)) : nullptr;
    }

    /** Fin dove si e' ascoltato, in colonne; -1 se non sta suonando questa presa. */
    int playedColumn() const
    {
        auto c = getClip();

        if (c == nullptr || ! c->edit.getTransport().isPlaying())
            return -1;

        const auto position = c->getPosition();
        const double x = (c->edit.getTransport().getPosition() - position.getStart()).inSeconds() / juce::jmax (0.001, position.getLength().inSeconds());
        return x < 0.0 || x > 1.0 ? -1 : (int) (x * (double) (getWidth() - 10) / pitch);
    }

    te::AudioTrack* track = nullptr;
    recording::Recorder* recorder = nullptr;
    te::EditItemID clip;
    juce::String caption;
    std::unique_ptr<te::SmartThumbnail> thumbnail;
    bool wasLive = false, used = true;
    int shownColumn = -1;
};

/** Il nome di una corsia, con la spia accesa se e' quella che si sente. */
class GuitarRecordBar::LaneLabel final : public juce::Button
{
public:
    explicit LaneLabel (const juce::String& laneName) : juce::Button (laneName) {}

    void setColour (juce::Colour c)
    {
        if (std::exchange (colour, c) != c)
            repaint();
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds().withTrimmedLeft (haloSpace);
        const bool on = getToggleState();
        surface::led (g, r.removeFromLeft (8).toFloat().getCentre(), 8.0f, colour, on);
        g.setFont (fonts::ui (12.0f, fonts::Weight::semibold));
        g.setColour (on || over ? colours::text : colours::textMid);
        g.drawText (getName(), r.withTrimmedLeft (7), juce::Justification::centredLeft, true);
    }

    static constexpr int haloSpace = 6;     ///< attorno alla spia, per l'alone

private:
    juce::Colour colour;
};

//==============================================================================
GuitarRecordBar::GuitarRecordBar (te::Engine& e)
    : engine (e), button (std::make_unique<RecordButton>()), di (std::make_unique<Lane>()), sound (std::make_unique<Lane>()),
      diLabel (std::make_unique<LaneLabel> ("DI")), soundLabel (std::make_unique<LaneLabel> ("Suono"))
{
    button->onClick = [this] { toggle(); };

    countInButton.setBaseColour (colours::panelLight);
    countInButton.setIcon (icons::metronome());
    countInButton.setTooltip ("Battute contate dal metronomo prima di registrare");
    countInButton.onClick = [this] { showCountInMenu(); };

    replayButton.setBaseColour (colours::panelLight);
    replayButton.setIcon (icons::play());
    replayButton.setTooltip ("Riascolta questa presa dall'inizio");
    replayButton.onClick = [this] { replay(); };

    presetButton.setBaseColour (colours::panelLight);
    presetButton.setIcon (icons::swap());
    presetButton.setTooltip ("Suona la chitarra pulita di questa presa con un altro preset: diventa una presa nuova, da confrontare");
    presetButton.onClick = [this] { showPresetMenu(); };

    diLabel->setTooltip ("Clic per sentire la chitarra pulita, attraverso ampli e pedali di adesso");
    diLabel->onClick = [this] { listenTo (findClip (getShownTake().di)); };
    soundLabel->setTooltip ("Clic per sentire il suono com'era quando l'hai registrato");
    soundLabel->setColour (colours::accent);
    soundLabel->onClick = [this] { listenTo (findClip (getShownTake().sound)); };

    for (auto* b : { &previousTake, &nextTake })
    {
        b->setDrawsBackground (true);
        b->onClick = [this, step = b == &previousTake ? -1 : 1]
        {
            chosen = juce::jlimit (0, juce::jmax (0, (int) takes.size() - 1), chosen + step);

            // Quella che si guarda e' quella che suona
            if (juce::isPositiveAndBelow (chosen, (int) takes.size()))
                listenTo (findClip (takes[(size_t) chosen].di.isValid() ? takes[(size_t) chosen].di : takes[(size_t) chosen].sound));
        };
        addAndMakeVisible (b);
    }

    const char* tips[] = { "Registra solo la chitarra pulita: il suono si potra' cambiare anche dopo",
                           "Registra la chitarra pulita e, su una traccia a parte, il suono di adesso",
                           "Registra solo il suono di adesso, gia' pronto" };

    for (int i = 0; i < 3; ++i)
    {
        modes[i].setTooltip (tips[i]);
        modes[i].setOnColours (colours::panelLight, colours::text);
        modes[i].onClick = [this, i]
        {
            if (track == nullptr || recorder == nullptr || recording)
                return;

            guitar::setRecordMode (*recorder, *track, (guitar::RecordMode) i);
            refresh();
        };
        addAndMakeVisible (modes[i]);
    }

    for (auto c : std::initializer_list<juce::Component*> { button.get(), di.get(), sound.get(), diLabel.get(), soundLabel.get(), &countInButton, &replayButton, &presetButton })
        addAndMakeVisible (c);
}

GuitarRecordBar::~GuitarRecordBar() = default;

void GuitarRecordBar::setHasInput (bool b)
{
    button->setEnabled (b || recording);     // una presa in corso si deve poter fermare
    button->setTooltip (b ? "Registra la chitarra da dove sta la testina (F9)" : "Per registrare serve un ingresso audio");
    di->setEmptyText (b ? "Premi Registra: qui compare la chitarra pulita" : "Per registrare serve un ingresso audio");
    sound->setEmptyText (b ? "E qui il suono con ampli ed effetti" : "");
}

void GuitarRecordBar::setTrack (te::AudioTrack* t, recording::Recorder* r)
{
    track = t;
    recorder = r;
    takes.clear();
    chosen = 0;
    di->set (t, r);
    sound->set (nullptr, r);
    refresh();
}

void GuitarRecordBar::toggle()
{
    if (track == nullptr || recorder == nullptr)
        return;

    guitar::toggleRecording (*recorder, *track, [safe = juce::Component::SafePointer (this)] (juce::Result r)
    {
        if (safe == nullptr)
            return;

        if (r.failed() && safe->onProblem != nullptr)
            safe->onProblem (r.getErrorMessage());
        else if (r.wasOk() && safe->onStatus != nullptr)
            safe->onStatus (safe->track != nullptr && safe->track->edit.getTransport().isRecording()
                                ? juce::String ("Registrazione in corso")
                                : juce::String ("Presa registrata: premi Riascolta per sentirla"));
    });
}

void GuitarRecordBar::replay()
{
    if (track == nullptr || recording || ! juce::isPositiveAndBelow (chosen, (int) takes.size()))
        return;

    auto& transport = track->edit.getTransport();

    if (std::exchange (replaying, false) && transport.isPlaying())
        return transport.stop (false, false);

    transport.setPosition (takes[(size_t) chosen].start);
    transport.play (false);
    replaying = true;
}

/** Il riascolto finisce con la presa: non prosegue nel resto del brano. */
void GuitarRecordBar::updateReplay (const te::Clip* shown)
{
    auto& transport = track->edit.getTransport();

    if (recording || shown == nullptr || ! transport.isPlaying())
        replaying = false;
    else if (replaying && transport.getPosition() >= shown->getPosition().getEnd())
    {
        replaying = false;
        transport.stop (false, false);
        transport.setPosition (shown->getPosition().getStart());
    }

    replayButton.setIcon (replaying ? icons::stop() : icons::play());
    replayButton.setButtonText (replayButton.getWidth() < 60 ? "" : replaying ? "Ferma" : "Riascolta");
}

void GuitarRecordBar::findTakes()
{
    auto found = guitar::getTakes (*track);

    if (found.size() != takes.size())
        chosen = juce::jmax (0, found.size() > takes.size() ? (int) found.size() - 1 : juce::jmin (chosen, (int) found.size() - 1));

    takes = std::move (found);
}

/** La presa scelta. Una rifatta con un altro preset porta con se' la DI da cui viene. */
guitar::Take GuitarRecordBar::getShownTake() const
{
    if (! juce::isPositiveAndBelow (chosen, (int) takes.size()))
        return {};

    auto take = takes[(size_t) chosen];

    if (! take.di.isValid())
        take.di = guitar::getDiOf (*track, take);

    return take;
}

te::Clip* GuitarRecordBar::findClip (te::EditItemID id) const
{
    return track != nullptr && id.isValid() ? te::findClipForID (track->edit, id) : nullptr;
}

/** Sceglie quale delle due corsie si sente. */
void GuitarRecordBar::listenTo (te::Clip* c)
{
    if (c == nullptr || recording || track == nullptr)
        return;

    track->edit.getUndoManager().beginNewTransaction ("Scegli la presa");
    guitar::listenTo (*track, *c);
    refresh();
    repaint();
}

void GuitarRecordBar::showPresetMenu()
{
    if (track == nullptr || getSounds == nullptr || findClip (getShownTake().di) == nullptr)
        return;

    juce::PopupMenu m;
    m.addSectionHeader ("Suona questa presa con");
    bool factory = false;

    for (auto& s : getSounds())
    {
        if (s.isFactory() && ! std::exchange (factory, true) && m.getNumItems() > 1)
            m.addSeparator();

        m.addItem (s.name, [safe = juce::Component::SafePointer (this), s]
        {
            if (safe != nullptr)
                safe->playThrough (s);
        });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton));
}

void GuitarRecordBar::playThrough (const guitar::Sound& s)
{
    auto clip = track != nullptr ? dynamic_cast<te::WaveAudioClip*> (findClip (getShownTake().di)) : nullptr;

    if (clip == nullptr)
        return;

    if (onStatus)
        onStatus ("Suono la presa con " + s.name + "...");

    const auto r = guitar::playThrough (*track, *clip, s);

    if (r.failed())
    {
        if (onProblem)
            onProblem (r.getErrorMessage());

        return;
    }

    refresh();
    replay();

    if (onStatus)
        onStatus ("Presa nuova con " + s.name + ": con le frecce torni a quella di prima");
}

juce::String GuitarRecordBar::countInText() const
{
    if (track == nullptr)
        return {};

    switch (track->edit.getCountInMode())
    {
        case te::Edit::CountIn::oneBar:     return "Attacco: 1 battuta";
        case te::Edit::CountIn::twoBar:     return "Attacco: 2 battute";
        case te::Edit::CountIn::oneBeat:    return "Attacco: 1 movimento";
        case te::Edit::CountIn::twoBeat:    return "Attacco: 2 movimenti";
        case te::Edit::CountIn::none:       break;
    }

    return "Attacco: subito";
}

void GuitarRecordBar::showCountInMenu()
{
    if (track == nullptr)
        return;

    juce::PopupMenu m;

    for (auto [name, mode] : { std::pair { "Subito", te::Edit::CountIn::none }, { "Dopo 1 battuta", te::Edit::CountIn::oneBar }, { "Dopo 2 battute", te::Edit::CountIn::twoBar } })
        m.addItem (name, true, track->edit.getCountInMode() == mode, [safe = juce::Component::SafePointer (this), mode = mode]
        {
            if (safe != nullptr && safe->track != nullptr)
            {
                safe->track->edit.setCountInMode (mode);
                safe->refresh();
            }
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (countInButton));
}

void GuitarRecordBar::refresh()
{
    if (track == nullptr || recorder == nullptr)
        return;

    const auto mode = guitar::getRecordMode (*track);
    auto soundTrack = guitar::findSoundTrack (*track);
    const bool now = track->edit.getTransport().isRecording();

    if (! now)
        findTakes();

    const auto shownTake = getShownTake();
    sound->set (soundTrack, recorder);

    // Accesa la corsia che si sente; mentre si registra, e prima della prima presa, quelle che si registrano
    const auto isHeard = [this, now] (te::EditItemID id, bool recorded)
    {
        auto c = findClip (id);
        return now || takes.empty() ? recorded : c != nullptr && ! c->isMuted();
    };

    for (auto& [lane, label, on, there] : { std::tuple { di.get(), diLabel.get(), isHeard (shownTake.di, mode != guitar::RecordMode::sound), shownTake.di.isValid() },
                                            std::tuple { sound.get(), soundLabel.get(), isHeard (shownTake.sound, mode != guitar::RecordMode::di), shownTake.sound.isValid() } })
    {
        lane->setUsed (on);
        label->setToggleState (on, juce::dontSendNotification);
        label->setEnabled (there && ! now);
    }

    diLabel->setColour (track->getColour());
    presetButton.setEnabled (shownTake.di.isValid() && ! now);
    sound->setCaption (shownTake.sound.isValid() && ! now ? guitar::getPresetOf (*track, shownTake.sound) : juce::String());
    di->refresh (shownTake.di);
    sound->refresh (shownTake.sound);

    for (int i = 0; i < 3; ++i)
        modes[i].setToggleState (i == (int) mode, juce::dontSendNotification);

    button->setToggleState (now, juce::dontSendNotification);

    auto main = mode == guitar::RecordMode::sound ? soundTrack : track;
    auto take = main != nullptr ? recorder->getLiveTake (*main) : nullptr;
    double seconds = 0.0;
    juce::String note = takes.empty() ? juce::String ("Nessuna presa") : "Presa " + juce::String (chosen + 1) + " di " + juce::String (takes.size());

    const auto shownClip = findClip (shownTake.di.isValid() ? shownTake.di : shownTake.sound);
    updateReplay (shownClip);

    if (now)
    {
        if (take != nullptr)
            seconds = (track->edit.getTransport().getPosition() - take->start).inSeconds();

        note = seconds < 0.0 ? juce::String ("Conto alla rovescia...") : "Presa " + juce::String (takes.size() + 1) + " in corso";
        seconds = juce::jmax (0.0, seconds);
    }
    else if (shownClip != nullptr)
    {
        // Ferma, la durata della presa scelta
        seconds = shownClip->getPosition().getLength().inSeconds();
    }

    const auto text = juce::String::formatted ("%02d:%04.1f", (int) (seconds / 60.0), std::floor (std::fmod (seconds, 60.0) * 10.0) / 10.0);
    previousTake.setEnabled (! now && chosen > 0);
    nextTake.setEnabled (! now && chosen + 1 < (int) takes.size());
    replayButton.setEnabled (! now && ! takes.empty());

    if (text != timeText || note != noteText || now != recording)
    {
        timeText = text;
        noteText = note;
        recording = now;
        countInButton.setEnabled (! now);

        for (auto& m : modes)
            m.setEnabled (! now);

        repaint();
    }

    const auto countIn = countInText();
    countInButton.setButtonText (countInButton.getWidth() >= 140 ? countIn
                                 : track->edit.getCountInMode() == te::Edit::CountIn::none ? juce::String ("Subito") : countIn.fromFirstOccurrenceOf (": ", false, false));
}

void GuitarRecordBar::paint (juce::Graphics& g)
{
    surface::panel (g, getLocalBounds().toFloat(), 12.0f);

    // Mentre registra lo dice tutta la barra, non solo il pulsante
    if (recording)
        surface::ring (g, getLocalBounds().toFloat().withTrimmedBottom (4.0f).reduced (1.5f, 0.5f), 12.0f, theme::fill (colours::record), 2.0f);

    surface::display (g, timeArea.toFloat(), 7.0f);
    g.setColour (recording ? theme::lit (colours::record) : colours::displayText);
    g.setFont (fonts::mono (16.0f));
    g.drawText (timeText, timeArea, juce::Justification::centred, false);
    g.setColour (recording ? theme::readable (colours::record) : takes.empty() ? colours::textDim : colours::text);
    g.setFont (fonts::ui (12.0f, fonts::Weight::medium));
    g.drawText (noteText, noteArea, juce::Justification::centred, true);

    surface::well (g, modeArea.toFloat(), 8.0f);
}

void GuitarRecordBar::resized()
{
    auto r = getLocalBounds().withTrimmedBottom (2).reduced (12, 9);
    const bool wide = r.getWidth() >= 940;
    auto top = r.removeFromTop (juce::jlimit (30, 34, r.getHeight() * 3 / 10));
    r.removeFromTop (6);

    button->setBounds (top.removeFromLeft (112));
    top.removeFromLeft (10);
    timeArea = top.removeFromLeft (96);
    top.removeFromLeft (10);

    const auto small = [&top] (int width) { return top.removeFromLeft (width).withSizeKeepingCentre (width, 28); };
    previousTake.setBounds (small (28));
    noteArea = top.removeFromLeft (wide ? 132 : 96);
    nextTake.setBounds (small (28));
    top.removeFromLeft (8);
    replayButton.setBounds (small (wide ? 102 : 32));
    top.removeFromLeft (6);
    presetButton.setBounds (small (wide ? 166 : 32));
    presetButton.setButtonText (wide ? "Prova un altro preset" : "");

    // Stretto, il conteggio dice solo quante battute
    const int countInWidth = wide ? 158 : 104;
    countInButton.setBounds (top.removeFromRight (countInWidth).withSizeKeepingCentre (countInWidth, 28));
    top.removeFromRight (10);
    const int modesWidth = juce::jmin (246, top.getWidth() - 10);
    modeArea = top.removeFromRight (modesWidth).withSizeKeepingCentre (modesWidth, 32);
    auto m = modeArea.reduced (3);

    for (int i = 0; i < 3; ++i)
        modes[i].setBounds (m.removeFromLeft (i == 0 ? m.getWidth() * 29 / 100 : m.getWidth() / (3 - i)));

    auto first = r.removeFromTop ((r.getHeight() - 5) / 2);
    r.removeFromTop (5);
    diLabel->setBounds (first.removeFromLeft (62).withLeft (r.getX() - LaneLabel::haloSpace));
    soundLabel->setBounds (r.removeFromLeft (62).withLeft (r.getX() - 62 - LaneLabel::haloSpace));
    di->setBounds (first);
    sound->setBounds (r);
}

} // namespace sonora
