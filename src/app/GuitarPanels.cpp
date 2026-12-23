/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarPanels.h"
#include "AudioClipEditor.h"
#include "RecordingUI.h"
#include "Settings.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    void drawCard (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour c, float radius = 12.0f)
    {
        g.setColour (c);
        g.fillRoundedRectangle (r.toFloat(), radius);
    }

    const juce::Colour guitarColour (0xfff2a04a);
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
namespace
{
    float centsToX (juce::Rectangle<float> r, float cents)
    {
        return juce::jmap (juce::jlimit (-50.0f, 50.0f, cents), -50.0f, 50.0f, r.getX(), r.getRight());
    }
}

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
    g.setColour (colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
    auto r = getLocalBounds().reduced (14, 0);

    if (muted)
    {
        g.setColour (colours::warning);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.75f), 10.0f, 1.5f);
        g.setFont (fonts::ui (large ? 16.0f : 11.5f, fonts::Weight::semibold));
        g.drawText ("Muto", r.removeFromRight (large ? 58 : 38), juce::Justification::centredRight);
    }

    const auto& note = reading.note;
    const bool inTune = note && std::abs (note->cents) <= 5.0f;
    const auto main = (! note ? colours::textDim : inTune ? colours::play : colours::warning).withAlpha (reading.faded ? 0.5f : 1.0f);

    auto name = r.removeFromLeft (large ? 116 : 46);
    const float noteSize = large ? 56.0f : 22.0f;
    g.setColour (main);

    if (note)
    {
        const auto font = fonts::ui (noteSize, fonts::Weight::semibold);
        const auto text = TunerReading::nameOf (*note);
        const int w = (int) juce::GlyphArrangement::getStringWidth (font, text) + 2;
        g.setFont (font);
        g.drawText (text, name.removeFromLeft (w), juce::Justification::centredLeft, false);
        g.setFont (fonts::ui (large ? 22.0f : 12.0f, fonts::Weight::semibold));
        g.drawText (juce::String (TunerReading::octaveOf (*note)), name.withTrimmedTop (large ? 26 : 8), juce::Justification::centredLeft, false);
    }
    else
    {
        g.setFont (fonts::ui (noteSize, fonts::Weight::semibold));
        g.drawText ("-", name, juce::Justification::centredLeft);
    }

    g.setFont (fonts::mono (large ? 14.0f : 11.0f));
    g.setColour (colours::textMid);
    auto cents = r.removeFromRight (large ? 84 : 62);

    if (note)
    {
        const int c = juce::roundToInt (note->cents);
        g.drawText ((c > 0 ? "+" : "") + juce::String (c) + " cent", cents, juce::Justification::centredRight);
    }

    if (! reading.running)
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (large ? 15.0f : 11.5f));
        g.drawText ("Accendi Ascolto per accordare", r.getUnion (cents), juce::Justification::centred);
        return;
    }

    const auto scale = r.reduced (6, 0).toFloat();

    for (int c = -50; c <= 50; c += 5)
    {
        const float h = (c % 25 == 0 ? 18.0f : 12.0f) * (large ? 2.6f : 1.0f);
        g.setColour (std::abs (c) <= 5 ? colours::play.withAlpha (0.7f) : colours::outline);
        g.fillRect (centsToX (scale, (float) c) - 0.75f, scale.getCentreY() - h / 2.0f, 1.5f, h);
    }

    if (note)
    {
        g.setColour (main);
        g.fillRoundedRectangle (juce::Rectangle<float> (large ? 5.0f : 3.5f, large ? 58.0f : 24.0f).withCentre ({ centsToX (scale, note->cents), scale.getCentreY() }), 1.5f);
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

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds();
        const bool on = getToggleState();
        drawCard (g, r, on || over ? colours::panelLight : colours::background, 10.0f);

        if (on)
        {
            g.setColour (guitarColour);
            g.drawRoundedRectangle (r.toFloat().reduced (0.75f), 10.0f, 1.5f);
        }

        r.reduce (16, 0);
        auto dot = r.removeFromLeft (16).withSizeKeepingCentre (15, 15).toFloat();
        g.setColour (on ? guitarColour : colours::textDim);
        g.drawEllipse (dot.reduced (1.0f), on ? 4.0f : 1.5f);
        r.removeFromLeft (14);

        auto state = r.removeFromRight (100);
        const bool found = level.getHighest() > guitarlevel::low;
        g.setColour (found ? colours::play : colours::textDim);
        g.setFont (fonts::ui (12.0f));
        g.drawText (found ? "Segnale trovato" : level.getHighest() > guitarlevel::silent ? "Appena udibile" : "Silenzio",
                    state, juce::Justification::centredRight);
        r.removeFromRight (12);

        auto bar = r.removeFromRight (juce::jmin (150, r.getWidth() * 2 / 5)).withSizeKeepingCentre (juce::jmin (150, r.getWidth() * 2 / 5), 6).toFloat();
        g.setColour (colours::outline);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (colours::play);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, (level.getLevel() + 60.0f) / 60.0f)), 3.0f);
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

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds();
        const bool on = getToggleState();
        drawCard (g, r, on || over ? colours::panelLight : colours::background, 10.0f);

        if (on)
        {
            g.setColour (guitarColour);
            g.drawRoundedRectangle (r.toFloat().reduced (0.75f), 10.0f, 1.5f);
        }

        r = r.reduced (16, 0).withSizeKeepingCentre (r.getWidth() - 32, 42);
        g.setColour (colours::text);
        g.setFont (fonts::ui (14.0f, fonts::Weight::medium));
        g.drawText (getName(), r.removeFromTop (22), juce::Justification::centredLeft, true);
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.0f));
        g.drawText (description, r, juce::Justification::centredLeft, true);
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

    headphonesButton.setBaseColour (colours::panelLight);
    headphonesButton.setOnColours (colours::play, colours::ink);
    headphonesButton.setTooltip ("Con le cuffie la chitarra non torna nelle corde o nel microfono: l'ascolto parte subito");
    headphonesButton.onClick = [this]
    {
        choice.headphones = ! choice.headphones;
        headphonesButton.setToggleState (choice.headphones, juce::dontSendNotification);
        repaint (warningArea);
    };
    addAndMakeVisible (headphonesButton);

    playButton.setOnColours (colours::accent, colours::ink);
    playButton.setToggleState (true, juce::dontSendNotification);
    playButton.onClick = [this]
    {
        choice.ready = true;

        if (onPlay)
            onPlay (choice);
    };
    addAndMakeVisible (playButton);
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

    headphonesButton.setToggleState (choice.headphones, juce::dontSendNotification);
    rows.clear();
    updateInputs();
    repaint();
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

    // Le scelte salvate prima portano il nome della porta
    if (auto d = recording::findAudioInput (engine, choice.input))
        choice.input = recording::getAudioInputID (*d);

    const bool known = std::any_of (rows.begin(), rows.end(), [this] (auto& r) { return r->choice.id == choice.input; });
    choose (known ? choice.input : rows.empty() ? juce::String() : rows.front()->choice.id, known && chosenByHand);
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
    g.drawText ("Collega la chitarra", r.removeFromTop (38), juce::Justification::centredLeft);
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (14.0f));
    g.drawText ("Tre passi e suoni. Ondaria li ricorda per i prossimi progetti.", r, juce::Justification::topLeft);

    const auto step = [&g] (juce::Rectangle<int> card, int number, const juce::String& text)
    {
        drawCard (g, card, colours::panel);
        auto t = card.reduced (20, 18).removeFromTop (28);
        auto circle = t.removeFromLeft (26).withSizeKeepingCentre (26, 26);
        g.setColour (colours::panelLight);
        g.fillEllipse (circle.toFloat());
        g.setColour (colours::text);
        g.setFont (fonts::mono (12.0f));
        g.drawText (juce::String (number), circle, juce::Justification::centred);
        g.setFont (fonts::ui (16.0f, fonts::Weight::semibold));
        g.drawText (text, t.withTrimmedLeft (10), juce::Justification::centredLeft, true);
    };

    step (inputCard, 1, "Suona una corda: quale ingresso si muove?");
    step (levelCard, 2, "Suona forte e regola il livello");
    step (soundCard, 3, "Scegli da dove partire");

    if (rows.empty())
    {
        g.setColour (colours::warning);
        g.setFont (fonts::ui (13.0f));
        g.drawFittedText ("Nessun ingresso audio attivo. Apri le impostazioni audio e scegli la scheda a cui colleghi la chitarra.",
                          inputCard.reduced (20, 60), juce::Justification::topLeft, 3, 1.0f);
    }

    // Barra del livello, con la zona giusta
    const auto bar = barArea.toFloat();
    const auto xFor = [bar] (float db) { return bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
    const float good = -18.0f;
    g.setColour (colours::background);
    g.fillRoundedRectangle (bar, 6.0f);
    g.setColour (colours::play.withAlpha (0.25f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (good), bar.getY(), xFor (guitarlevel::high), bar.getBottom()));
    g.setColour (colours::record.withAlpha (0.3f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (guitarlevel::high), bar.getY(), bar.getRight(), bar.getBottom()));
    g.setColour (level.getLevel() > guitarlevel::high ? colours::record : colours::play);
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (bar.getX(), bar.getCentreY() - 5.0f, xFor (level.getLevel()), bar.getCentreY() + 5.0f));

    if (peak > -59.0f)
    {
        g.setColour (colours::text);
        g.fillRect (xFor (peak) - 1.0f, bar.getY(), 2.0f, bar.getHeight());
    }

    g.setFont (fonts::ui (12.0f));
    const auto labels = barArea.translated (0, barArea.getHeight() + 4).withHeight (18);
    g.setColour (colours::textMid);
    g.drawText ("Basso", labels, juce::Justification::centredLeft);
    g.setColour (colours::play);
    g.drawText ("Giusto", labels.withLeft ((int) xFor (good)), juce::Justification::centredLeft);
    g.setColour (colours::record);
    g.drawText ("Troppo", labels.withLeft ((int) xFor (guitarlevel::high)).withWidth (60), juce::Justification::centredLeft);

    auto label = trimLabel;
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (13.0f));
    g.drawText ("Trim", label.removeFromTop (18), juce::Justification::centred);
    g.setColour (colours::text);
    g.setFont (fonts::mono (12.0f));
    const double db = juce::jmap (trim.getValue(), -24.0, 24.0);
    g.drawText ((db > 0.04 ? "+" : "") + juce::String (std::abs (db) < 0.05 ? 0.0 : db, 1) + " dB", label, juce::Justification::centredTop);

    g.setColour (colours::textMid);
    g.setFont (fonts::ui (12.0f));
    g.drawFittedText (juce::String::fromUTF8 ("Prima usa il guadagno della scheda audio, poi il trim. Se la spia CLIP si accende sulla scheda, qui non si pu\xc3\xb2 rimediare."),
                      adviceArea, juce::Justification::bottomLeft, 3, 1.0f);

    // Rischio di fischio
    const auto tone = choice.headphones ? colours::play : colours::warning;
    drawCard (g, warningArea, tone.withAlpha (0.14f), 10.0f);
    g.setColour (tone);
    auto w = warningArea.reduced (18, 6);

    if (choice.headphones)
        icons::draw (g, icons::headphones(), w.removeFromLeft (18).withSizeKeepingCentre (18, 18).toFloat(), tone);
    else
    {
        const auto t = w.removeFromLeft (20).withSizeKeepingCentre (20, 18).toFloat();
        juce::Path p;
        p.addTriangle (t.getCentreX(), t.getY(), t.getX(), t.getBottom(), t.getRight(), t.getBottom());
        g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved));
        g.fillRect (t.getCentreX() - 0.8f, t.getY() + 6.5f, 1.6f, 5.0f);
        g.fillRect (t.getCentreX() - 0.8f, t.getY() + 13.0f, 1.6f, 1.8f);
    }

    g.setColour (colours::text);
    g.setFont (fonts::ui (13.0f));
    g.drawFittedText (choice.headphones ? "Con le cuffie l'ascolto si accende appena premi Suona."
                                        : juce::String::fromUTF8 ("L'ascolto resta spento: se esce dalle casse, la chitarra pu\xc3\xb2 fischiare. Usa le cuffie, "
                                                                  "oppure abbassa il volume prima di accenderlo."),
                      w.withTrimmedLeft (14), juce::Justification::centredLeft, 2, 1.0f);
}

void GuitarSetup::resized()
{
    auto r = getLocalBounds().reduced (16, 12);
    r = r.withSizeKeepingCentre (juce::jmin (1080, r.getWidth()), juce::jmin (620, r.getHeight()));
    constexpr int space = 16;

    heading = r.removeFromTop (juce::jmin (76, r.getHeight() / 8));
    auto bottom = r.removeFromBottom (60);
    r.removeFromBottom (space);
    soundCard = r.removeFromBottom (juce::jlimit (110, 156, r.getHeight() / 3));
    r.removeFromBottom (space);
    inputCard = r.removeFromLeft ((r.getWidth() - space) / 2);
    r.removeFromLeft (space);
    levelCard = r;

    auto in = inputCard.reduced (20, 18);
    auto title = in.removeFromTop (28);
    in.removeFromTop (12);
    juce::ignoreUnused (title);
    settingsButton.setBounds (in.removeFromBottom (30).removeFromLeft (160));
    in.removeFromBottom (10);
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

    auto sc = soundCard.reduced (20, 18);
    sc.removeFromTop (28 + 10);
    const int w = (sc.getWidth() - 3 * 10) / 4;

    for (auto& s : sounds)
    {
        s->setBounds (sc.removeFromLeft (w));
        sc.removeFromLeft (10);
    }

    auto buttons = bottom.withSizeKeepingCentre (bottom.getWidth(), 48);
    playButton.setBounds (buttons.removeFromRight (96));
    buttons.removeFromRight (space);
    headphonesButton.setBounds (buttons.removeFromRight (120));
    warningArea = bottom.withRight (buttons.getRight() - space);
}

//==============================================================================
class GuitarRecordBar::RecordButton final : public juce::Button
{
public:
    RecordButton() : juce::Button ("Registra") { setTooltip ("Registra la chitarra da dove sta la testina (F9)"); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds();
        g.setColour (over || down ? colours::record.brighter (0.12f) : colours::record);
        g.fillRoundedRectangle (r.toFloat(), 11.0f);
        g.setColour (colours::ink);
        const juce::String label = getToggleState() ? "Ferma" : "Registra";
        const auto font = fonts::ui (15.0f, fonts::Weight::semibold);
        const int w = (int) juce::GlyphArrangement::getStringWidth (font, label) + 4;
        auto c = r.withSizeKeepingCentre (w + 24, r.getHeight());
        const auto symbol = c.removeFromLeft (14).withSizeKeepingCentre (13, 13).toFloat();

        if (getToggleState())
            g.fillRoundedRectangle (symbol, 2.5f);
        else
            g.fillEllipse (symbol);

        g.setFont (font);
        g.drawText (label, c.withTrimmedLeft (10), juce::Justification::centredLeft, false);
    }
};

/** Una scritta che si puo' cliccare. */
class GuitarRecordBar::TextButton final : public juce::Button
{
public:
    TextButton() : juce::Button ({}) {}

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        g.setColour (over ? colours::text : colours::textDim);
        g.setFont (fonts::ui (11.5f));
        g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centredLeft, true);
    }
};

/** L'onda di una traccia: la presa in corso, o l'ultima fatta. */
class GuitarRecordBar::Lane final : public juce::Component
{
public:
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

    void refresh()
    {
        const bool live = track != nullptr && recorder != nullptr && recorder->getLiveTake (*track) != nullptr;
        te::WaveAudioClip* last = nullptr;

        if (track != nullptr && ! live)
            for (auto c : track->getClips())
                if (auto w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && (last == nullptr || w->itemID.getRawID() > last->itemID.getRawID()))
                    last = w;

        const auto id = last != nullptr ? last->itemID : te::EditItemID();

        if (id != clip)
        {
            clip = id;
            thumbnail = last != nullptr ? std::make_unique<te::SmartThumbnail> (last->edit.engine, te::AudioFile (last->edit.engine, last->getOriginalFile()), *this, &last->edit)
                                        : nullptr;
            repaint();
        }

        if (live || std::exchange (wasLive, live) != live)
            repaint();

        wasLive = live;
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour (colours::background.withMultipliedAlpha (used ? 1.0f : 0.5f));
        g.fillRoundedRectangle (area, 6.0f);

        if (track == nullptr)
            return;

        const auto colour = track->getColour();
        auto wave = area.reduced (4.0f, 3.0f);

        if (auto take = recorder != nullptr ? recorder->getLiveTake (*track) : nullptr)
        {
            // La finestra raddoppia ogni volta che la presa la riempie
            const auto now = juce::jmax (take->start, track->edit.getTransport().getPosition());
            const double length = (now - take->start).inSeconds();
            double window = 10.0;

            while (length > window)
                window *= 2.0;

            const auto filled = wave.withWidth (wave.getWidth() * (float) (length / window));
            recordingui::drawLiveTake (g, *take, filled, now, [] (te::TimePosition) { return 0.0f; }, colour);
            g.setColour (colours::record);
            g.fillRect (filled.getRight(), area.getY(), 1.5f, area.getHeight());
        }
        else if (auto c = thumbnail != nullptr ? dynamic_cast<te::AudioClipBase*> (te::findClipForID (track->edit, clip)) : nullptr)
        {
            drawWarpedWaveform (g, *thumbnail, *c, wave, colour.withAlpha (used ? 0.8f : 0.35f));
        }
    }

private:
    te::AudioTrack* track = nullptr;
    recording::Recorder* recorder = nullptr;
    te::EditItemID clip;
    std::unique_ptr<te::SmartThumbnail> thumbnail;
    bool wasLive = false, used = true;
};

//==============================================================================
GuitarRecordBar::GuitarRecordBar (te::Engine& e)
    : engine (e), button (std::make_unique<RecordButton>()), di (std::make_unique<Lane>()), sound (std::make_unique<Lane>()),
      countInButton (std::make_unique<TextButton>())
{
    button->onClick = [this] { toggle(); };
    countInButton->onClick = [this] { showCountInMenu(); };
    countInButton->setTooltip ("Battute contate dal metronomo prima di registrare");

    const char* tips[] = { "Registra solo la chitarra pulita: il suono si potra' cambiare anche dopo",
                           "Registra la chitarra pulita e, su una traccia a parte, il suono di adesso",
                           "Registra solo il suono di adesso, gia' pronto" };

    for (int i = 0; i < 3; ++i)
    {
        modes[i].setTooltip (tips[i]);
        modes[i].setOnColours (colours::outline.brighter (0.05f), colours::text);
        modes[i].onClick = [this, i]
        {
            if (track == nullptr || recorder == nullptr || recording)
                return;

            guitar::setRecordMode (*recorder, *track, (guitar::RecordMode) i);
            refresh();
        };
        addAndMakeVisible (modes[i]);
    }

    for (auto c : std::initializer_list<juce::Component*> { button.get(), di.get(), sound.get(), countInButton.get() })
        addAndMakeVisible (c);
}

GuitarRecordBar::~GuitarRecordBar() = default;

void GuitarRecordBar::setTrack (te::AudioTrack* t, recording::Recorder* r)
{
    track = t;
    recorder = r;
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
        if (safe != nullptr && safe->onStatus != nullptr)
            safe->onStatus (r.failed() ? r.getErrorMessage()
                            : safe->track != nullptr && safe->track->edit.getTransport().isRecording() ? juce::String ("Registrazione in corso")
                                                                                                       : juce::String ("Presa registrata: premi Play per riascoltarla"));
    });
}

juce::String GuitarRecordBar::countInText() const
{
    if (track == nullptr)
        return {};

    switch (track->edit.getCountInMode())
    {
        case te::Edit::CountIn::oneBar:     return "Conto alla rovescia: 1 battuta";
        case te::Edit::CountIn::twoBar:     return "Conto alla rovescia: 2 battute";
        case te::Edit::CountIn::oneBeat:    return "Conto alla rovescia: 1 movimento";
        case te::Edit::CountIn::twoBeat:    return "Conto alla rovescia: 2 movimenti";
        case te::Edit::CountIn::none:       break;
    }

    return "Senza conto alla rovescia";
}

void GuitarRecordBar::showCountInMenu()
{
    if (track == nullptr)
        return;

    juce::PopupMenu m;

    for (auto [name, mode] : { std::pair { "Nessuno", te::Edit::CountIn::none }, { "1 battuta", te::Edit::CountIn::oneBar }, { "2 battute", te::Edit::CountIn::twoBar } })
        m.addItem (name, true, track->edit.getCountInMode() == mode, [safe = juce::Component::SafePointer (this), mode = mode]
        {
            if (safe != nullptr && safe->track != nullptr)
            {
                safe->track->edit.setCountInMode (mode);
                safe->refresh();
            }
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (countInButton.get()));
}

void GuitarRecordBar::refresh()
{
    if (track == nullptr || recorder == nullptr)
        return;

    const auto mode = guitar::getRecordMode (*track);
    auto soundTrack = guitar::findSoundTrack (*track);
    sound->set (soundTrack, recorder);
    di->setUsed (mode != guitar::RecordMode::sound);
    sound->setUsed (mode != guitar::RecordMode::di);
    di->refresh();
    sound->refresh();

    for (int i = 0; i < 3; ++i)
        modes[i].setToggleState (i == (int) mode, juce::dontSendNotification);

    const bool now = track->edit.getTransport().isRecording();
    button->setToggleState (now, juce::dontSendNotification);

    auto main = mode == guitar::RecordMode::sound ? soundTrack : track;
    auto take = main != nullptr ? recorder->getLiveTake (*main) : nullptr;
    double seconds = 0.0;
    juce::String note;

    if (now && take != nullptr)
    {
        seconds = (track->edit.getTransport().getPosition() - take->start).inSeconds();
        note = seconds < 0.0 ? juce::String ("Conto alla rovescia...") : "Presa " + juce::String (main->getClips().size() + 1) + " in corso";
        seconds = juce::jmax (0.0, seconds);
    }

    const auto text = juce::String::formatted ("%02d:%04.1f", (int) (seconds / 60.0), std::floor (std::fmod (seconds, 60.0) * 10.0) / 10.0);

    if (text != timeText || note != noteText || now != recording)
    {
        timeText = text;
        noteText = note;
        recording = now;
        countInButton->setVisible (! now);

        for (auto& m : modes)
            m.setEnabled (! now);

        repaint();
    }

    countInButton->setButtonText (countInText());
}

void GuitarRecordBar::paint (juce::Graphics& g)
{
    drawCard (g, getLocalBounds(), colours::panel);
    g.setColour (recording ? colours::record : colours::text);
    g.setFont (fonts::mono (19.0f));
    g.drawText (timeText, timeArea, juce::Justification::centredLeft);
    g.setColour (colours::textDim);
    g.setFont (fonts::ui (11.5f));

    if (recording)
        g.drawText (noteText, noteArea, juce::Justification::centredLeft);

    if (track == nullptr)
        return;

    const auto label = [&g] (juce::Rectangle<int> r, juce::Colour c, const juce::String& a, const juce::String& b, bool used)
    {
        if (r.isEmpty())
            return;

        const float alpha = used ? 1.0f : 0.4f;
        g.setColour (c.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r.removeFromLeft (8).withSizeKeepingCentre (8, 8).toFloat(), 2.0f);
        r.removeFromLeft (8);
        const auto font = fonts::ui (12.0f);
        const int w = (int) juce::GlyphArrangement::getStringWidth (font, a) + 5;
        g.setFont (font);
        g.setColour (colours::text.withMultipliedAlpha (alpha));
        g.drawText (a, r.removeFromLeft (w), juce::Justification::centredLeft, true);
        g.setColour (colours::textDim.withMultipliedAlpha (alpha));
        g.drawText (b, r, juce::Justification::centredLeft, true);
    };

    const auto mode = guitar::getRecordMode (*track);
    label (diLabel, track->getColour(), "Chitarra", "DI", mode != guitar::RecordMode::sound);
    label (soundLabel, colours::accent, "Chitarra", "suono", mode != guitar::RecordMode::di);

    g.setColour (colours::textMid);
    g.setFont (fonts::ui (12.0f));
    g.drawText ("Cosa registrare", modeLabel, juce::Justification::centredLeft);
    g.setColour (colours::panelLight);
    g.fillRoundedRectangle (modeArea.toFloat(), 9.0f);
}

void GuitarRecordBar::resized()
{
    auto r = getLocalBounds().reduced (16, 10);
    button->setBounds (r.removeFromLeft (juce::jlimit (112, 150, r.getWidth() / 8)).withSizeKeepingCentre (juce::jlimit (112, 150, r.getWidth() / 8), juce::jmin (56, r.getHeight())));
    r.removeFromLeft (18);

    auto time = r.removeFromLeft (172).withSizeKeepingCentre (172, 46);
    timeArea = time.removeFromTop (25);
    noteArea = time;
    countInButton->setBounds (time);
    r.removeFromLeft (14);

    auto right = r.removeFromRight (250).withSizeKeepingCentre (250, 60);
    modeLabel = right.removeFromTop (22);
    right.removeFromTop (4);
    modeArea = right;
    auto m = modeArea.reduced (3);

    for (int i = 0; i < 3; ++i)
        modes[i].setBounds (m.removeFromLeft (i == 0 ? 70 : 87));

    r.removeFromRight (18);
    auto top = r.removeFromTop ((r.getHeight() - 8) / 2);
    r.removeFromTop (8);
    diLabel = top.removeFromLeft (124);
    soundLabel = r.removeFromLeft (124);
    di->setBounds (top);
    sound->setBounds (r);
}

} // namespace sonora
