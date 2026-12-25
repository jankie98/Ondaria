/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "TopBar.h"
#include "RecordingUI.h"
#include "Dots.h"
#include "Surface.h"
#include "session/Automation.h"
#include "session/Session.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    constexpr int logoSize = 30, gap = 9;
}

//==============================================================================
/** REC, con scritto dove finisce la registrazione. */
class TopBar::RecordButton final : public juce::Button
{
public:
    RecordButton() : juce::Button ("Registra")
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void setTarget (const juce::String& t)
    {
        if (std::exchange (target, t) == t)
            return;

        setTitle ("Registra: " + t);
        repaint();
    }

    /** Larghezza per la destinazione piu' lunga: cosi' la barra non si sposta cambiando vista. */
    static int getBestWidth()
    {
        return 47 + juce::roundToInt (juce::GlyphArrangement::getStringWidth (font(), text ("Arrangement")));
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto r = getLocalBounds().toFloat();
        const bool on = getToggleState();
        surface::raised (g, r, r.getHeight() * 0.5f, highlighted, down, on ? colours::record : juce::Colour());

        const auto colour = on ? theme::textOn (colours::record) : colours::record;
        const auto s = text (target);
        const float width = juce::GlyphArrangement::getStringWidth (font(), s);
        auto content = r.withTrimmedBottom (1.0f).withSizeKeepingCentre (17.0f + width, r.getHeight());
        g.setColour (colour.withMultipliedAlpha (on && ! recordingui::blinkOn() ? 0.35f : 1.0f));
        g.fillEllipse (content.removeFromLeft (10.0f).withSizeKeepingCentre (10.0f, 10.0f));
        g.setColour (colour);
        g.setFont (font());
        g.drawText (s, content.withTrimmedLeft (7.0f).expanded (2.0f, 0.0f), juce::Justification::centredLeft, false);
    }

private:
    static juce::Font font()                                { return fonts::ui (12.5f, fonts::Weight::semibold); }
    static juce::String text (const juce::String& t)        { return juce::String::fromUTF8 ("REC \xc2\xb7 ") + t; }

    juce::String target { "Arrangement" };
};

//==============================================================================
TopBar::TopBar (te::Engine& e) : engine (e), recordButton (std::make_unique<RecordButton>())
{
    menuButton.onClick = [this] { if (onShowMenu) onShowMenu(); };

    for (auto* b : { &sessionButton, &arrangementButton, &guitarButton })
    {
        b->setOnColours (colours::hover, colours::text);
        addAndMakeVisible (b);
    }

    sessionButton.setIcon (icons::session());
    arrangementButton.setIcon (icons::arrangement());
    guitarButton.setIcon (icons::guitar());
    sessionButton.setTooltip ("Session view: clip in griglia da lanciare (Tab per cambiare vista)");
    arrangementButton.setTooltip ("Arrangement: il brano sulla linea del tempo (Tab per cambiare vista)");
    sessionButton.onClick = [this] { setView (View::session); if (onViewChanged) onViewChanged (View::session); };
    arrangementButton.onClick = [this] { setView (View::arrangement); if (onViewChanged) onViewChanged (View::arrangement); };
    guitarButton.setTooltip ("Guitar Studio: ampli, effetti e registrazione della chitarra (Tab per cambiare vista)");
    guitarButton.onClick = [this] { setView (View::guitar); if (onViewChanged) onViewChanged (View::guitar); };
    setView (View::session);

    for (auto* b : { &menuButton, &undoButton, &redoButton, &playButton, &stopButton, &captureButton, &automationButton,
                     &loopButton, &metronomeButton, &moreButton })
    {
        b->setDrawsBackground (true);
        b->setIconSize (14.0f);
    }

    undoButton.onClick = [this] { if (edit != nullptr) edit->undo(); };
    redoButton.onClick = [this] { if (edit != nullptr) edit->redo(); };

    for (auto* b : { &playButton, &stopButton })
        b->setRadius (19.0f);

    playButton.setIconColour (colours::text);
    playButton.setActiveColour (colours::play);
    playButton.onClick = [this] { if (onTogglePlay) onTogglePlay(); };
    stopButton.setIconColour (colours::text);
    stopButton.setIconSize (12.0f);
    stopButton.onClick = [this] { if (onStop) onStop(); };

    recordButton->onClick = [this] { if (onRecord) onRecord(); };
    captureButton.setActiveColour (colours::accent);
    captureButton.setClickingTogglesState (false);
    captureButton.onClick = [this] { if (onCapture) onCapture(); };

    automationButton.setActiveColour (colours::record);
    automationButton.setClickingTogglesState (false);
    automationButton.onClick = [this] { toggleAutomation(); };

    loopButton.setClickingTogglesState (false);
    loopButton.onClick = [this]
    {
        if (edit != nullptr)
            edit->getTransport().looping = ! edit->getTransport().looping.get();
    };

    metronomeButton.onClick = [this]
    {
        if (edit != nullptr)
            edit->clickTrackEnabled = ! edit->clickTrackEnabled.get();
    };

    tempo.setOnDisplay (juce::Colour (0xff9db4ff));
    tempo.onChange = [this] (double bpm)
    {
        if (edit != nullptr)
        {
            edit->getUndoManager().beginNewTransaction ("Tempo");
            edit->tempoSequence.getTempos()[0]->setBpm (bpm);
        }
    };

    tapButton.setBaseColour (colours::panel);
    tapButton.setTooltip ("Batti il tempo: almeno tre clic a ritmo");
    tapButton.setTriggeredOnMouseDown (true);
    tapButton.onClick = [this] { tap(); };

    timeSigButton.setTextColour (colours::displayText);
    timeSigButton.setTooltip ("Metro del brano");
    timeSigButton.onClick = [this] { showTimeSigMenu(); };

    quantisationButton.setBaseColour (colours::panel);
    quantisationButton.setTooltip ("Quantizzazione del lancio delle clip");
    quantisationButton.onClick = [this] { quantisationMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&quantisationButton)); };

    paletteButton.setBaseColour (colours::panel);
    paletteButton.setIcon (icons::command());
    paletteButton.setTooltip ("Palette comandi: cerca azioni, device e plugin (Ctrl+K)");
    paletteButton.onClick = [this] { if (onShowCommandPalette) onShowCommandPalette(); };
    moreButton.onClick = [this] { showHiddenMenu(); };

    for (auto* c : std::initializer_list<juce::Component*> { &menuButton, &undoButton, &redoButton, &playButton, &stopButton,
                                                             recordButton.get(), &captureButton, &automationButton, &loopButton, &metronomeButton,
                                                             &tempo, &tapButton, &timeSigButton, &quantisationButton, &paletteButton })
        addAndMakeVisible (c);

    addChildComponent (moreButton);
    startTimerHz (30);
}

TopBar::~TopBar() = default;

void TopBar::setEdit (te::Edit* e)
{
    edit = e;
    timerCallback();
}

void TopBar::setView (View v)
{
    sessionButton.setToggleState (v == View::session, juce::dontSendNotification);
    arrangementButton.setToggleState (v == View::arrangement, juce::dontSendNotification);
    guitarButton.setToggleState (v == View::guitar, juce::dontSendNotification);
}

void TopBar::toggleAutomation()
{
    if (edit != nullptr)
        automation::setWriting (*edit, ! automation::isWriting (*edit));
}

void TopBar::tap()
{
    if (edit == nullptr)
        return;

    if (const auto bpm = taps.tap (juce::Time::getMillisecondCounterHiRes() / 1000.0))
    {
        // Tutti i colpi di una serie si annullano insieme
        if (taps.getNumTaps() == 3)
            edit->getUndoManager().beginNewTransaction ("Tempo battuto");

        edit->tempoSequence.getTempos()[0]->setBpm (*bpm);
    }
}

void TopBar::timerCallback()
{
    juce::String position ("01.1.1"), clock ("00:00.0");
    int newBeat = -1, newBeats = 4;

    if (edit != nullptr)
    {
        auto& t = edit->getTransport();
        auto& ts = edit->tempoSequence;
        const auto bb = ts.toBarsAndBeats (t.getPosition());
        position = juce::String (bb.bars + 1).paddedLeft ('0', 2) + "." + juce::String (bb.getWholeBeats() + 1) + "."
                    + juce::String ((int) (bb.getFractionalBeats().inBeats() * 4.0) + 1);

        const double seconds = std::max (0.0, t.getPosition().inSeconds());
        clock = juce::String ((int) seconds / 60).paddedLeft ('0', 2) + ":"
                    + juce::String (std::fmod (std::floor (seconds * 10.0) / 10.0, 60.0), 1).paddedLeft ('0', 4);

        const bool recording = isRecording != nullptr && isRecording();
        playButton.setToggleState (t.isPlaying(), juce::dontSendNotification);
        recordButton->setToggleState (recording, juce::dontSendNotification);

        if (getRecordTarget != nullptr)
            recordButton->setTarget (getRecordTarget());

        if (getRecordHint != nullptr)
            recordButton->setTooltip (getRecordHint());

        if (recording)
            recordButton->repaint();        // il punto lampeggia

        // Si accende quando c'e' qualcosa di appena suonato da catturare
        captureButton.setToggleState (canCapture != nullptr && canCapture(), juce::dontSendNotification);
        automationButton.setToggleState (automation::isWriting (*edit), juce::dontSendNotification);
        loopButton.setToggleState (t.looping.get(), juce::dontSendNotification);
        metronomeButton.setToggleState (edit->clickTrackEnabled.get(), juce::dontSendNotification);
        undoButton.setEnabled (edit->getUndoManager().canUndo());
        redoButton.setEnabled (edit->getUndoManager().canRedo());

        if (! tempo.isMouseButtonDown())
            tempo.setValue (ts.getTempos()[0]->getBpm(), juce::dontSendNotification);

        auto& sig = *ts.getTimeSigs()[0];
        newBeats = sig.numerator.get();
        newBeat = t.isPlaying() ? bb.getWholeBeats() : -1;
        timeSigButton.setButtonText (juce::String (newBeats) + "/" + juce::String (sig.denominator.get()));
        quantisationButton.setButtonText (session::getQuantisationNames()[(int) edit->getLaunchQuantisation().type.get()]);
    }

    if (position != positionText || clock != clockText || newBeat != beat || newBeats != beatsPerBar)
    {
        positionText = position;
        clockText = clock;
        beat = newBeat;
        beatsPerBar = newBeats;
        repaint (positionArea.getUnion (clockArea));
    }
}

void TopBar::showTimeSigMenu()
{
    if (edit == nullptr)
        return;

    juce::PopupMenu m;

    for (auto s : { "2/4", "3/4", "4/4", "5/4", "6/8", "7/8", "12/8" })
        m.addItem (s, true, timeSigButton.getButtonText() == s, [this, s]
        {
            if (edit != nullptr)
            {
                edit->getUndoManager().beginNewTransaction ("Metro");
                edit->tempoSequence.getTimeSigs()[0]->setStringTimeSig (s);
            }
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&timeSigButton));
}

juce::PopupMenu TopBar::quantisationMenu()
{
    juce::PopupMenu m;

    if (edit == nullptr)
        return m;

    auto names = session::getQuantisationNames();
    const auto current = (int) edit->getLaunchQuantisation().type.get();

    // Le voci piu' usate; le terzine e le puntate restano disponibili nel sottomenu.
    for (auto t : { te::LaunchQType::none, te::LaunchQType::eightBars, te::LaunchQType::fourBars, te::LaunchQType::twoBars,
                    te::LaunchQType::bar, te::LaunchQType::half, te::LaunchQType::quarter, te::LaunchQType::eighth,
                    te::LaunchQType::sixteenth })
        m.addItem (names[(int) t], true, current == (int) t, [this, t] { if (edit != nullptr) edit->getLaunchQuantisation().type = t; });

    juce::PopupMenu more;

    for (int i = 0; i < names.size(); ++i)
        more.addItem (names[i], true, current == i, [this, i]
        {
            if (edit != nullptr)
                edit->getLaunchQuantisation().type = (te::LaunchQType) i;
        });

    m.addSeparator();
    m.addSubMenu ("Altri valori", more);
    return m;
}

void TopBar::showHiddenMenu()
{
    if (edit == nullptr)
        return;

    juce::PopupMenu m;

    if (! quantisationButton.isVisible())
        m.addSubMenu ("Quantizzazione del lancio: " + quantisationButton.getButtonText(), quantisationMenu());

    if (! automationButton.isVisible())
        m.addItem ("Scrivi automazioni", true, automation::isWriting (*edit), [this] { toggleAutomation(); });

    if (! captureButton.isVisible())
        m.addItem ("Cattura quello che hai appena suonato", captureButton.getToggleState(), false, [this] { if (onCapture) onCapture(); });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moreButton));
}

//==============================================================================
void TopBar::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient::vertical (colours::panelTop, 0.0f, colours::panelBottom, (float) getHeight()));
    g.fillAll();
    g.setColour (colours::divider);
    g.fillRect (getLocalBounds().removeFromBottom (1));

    drawLogo (g, juce::Rectangle<int> (menuButton.getRight() + gap, 0, logoSize, getHeight()).withSizeKeepingCentre (logoSize, logoSize).toFloat());
    surface::well (g, sessionButton.getBounds().getUnion (guitarButton.getBounds()).expanded (3).toFloat(), 9.0f);

    // Display: posizione, orologio, tempo del brano
    surface::display (g, displayArea.toFloat(), 9.0f);
    dots::text (g, positionText, positionArea.toFloat(), positionText.length() > 6 ? 2.0f : 2.6f, colours::displayText);

    g.setColour (colours::displayText);
    g.setFont (fonts::mono (11.0f));
    g.drawText (clockText, clockArea.withHeight (16), juce::Justification::centredLeft);

    const auto lamps = clockArea.withTrimmedTop (18).toFloat();
    const float step = juce::jmin (10.0f, lamps.getWidth() / (float) juce::jmax (1, beatsPerBar));

    for (int i = 0; i < beatsPerBar; ++i)
    {
        g.setColour (i != beat ? colours::displayDim.withAlpha (0.35f) : theme::lit (i == 0 ? colours::warning : colours::accent));
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withSizeKeepingCentre (juce::jmin (6.0f, step - 1.0f), juce::jmin (6.0f, step - 1.0f))
                           .withPosition (lamps.getX() + (float) i * step, lamps.getY()));
    }

    g.setColour (colours::displayDim.withAlpha (0.25f));
    g.fillRect (separatorArea);
    g.setColour (colours::displayDim);
    g.setFont (fonts::ui (11.0f, fonts::Weight::semibold));
    g.drawText ("BPM", bpmArea, juce::Justification::centred);
}

void TopBar::resized()
{
    const auto r = getLocalBounds().withTrimmedBottom (1).reduced (12, 0);
    auto place = [&] (juce::Component& c, int& x, int width, int height)
    {
        c.setBounds (juce::Rectangle<int> (x, 0, width, r.getHeight()).withSizeKeepingCentre (width, height));
        x += width;
    };

    constexpr int displayWidth = 286, iconWidth = 32;
    const int recordWidth = RecordButton::getBestWidth();
    const int transport = 38 + 6 + 38 + 6 + recordWidth + gap + displayWidth + gap + 40 + gap + 2 * (iconWidth + 4);

    // Quanto serve in tutto; cedono, nell'ordine, la scorciatoia della palette, i nomi delle viste, poi i comandi meno urgenti
    bool shortcut = true, names = true, quantisation = true, writing = true, capture = true;

    auto needed = [&]
    {
        return 32 + gap + logoSize + gap + (names ? 90 + 118 + 128 : 3 * 40) + 10 + gap + 2 * iconWidth + 4 + gap + transport
                 + (capture ? iconWidth + 4 : 0) + (writing ? iconWidth + 4 : 0) + (quantisation ? 5 + 78 : 0)
                 + (capture && writing && quantisation ? 0 : iconWidth + 4) + gap + (shortcut ? 80 : iconWidth);
    };

    for (auto* option : { &shortcut, &names, &quantisation, &writing, &capture })
        if (needed() > r.getWidth())
            *option = false;

    const int spare = juce::jmax (0, r.getWidth() - needed());

    int x = r.getX();
    place (menuButton, x, 32, 32);
    x += gap + logoSize + gap + 3;
    place (sessionButton, x, names ? 90 : 40, 32);
    x += 2;
    place (arrangementButton, x, names ? 118 : 40, 32);
    x += 2;
    place (guitarButton, x, names ? 128 : 40, 32);
    x += 3 + gap;
    place (undoButton, x, iconWidth, 32);
    x += 4;
    place (redoButton, x, iconWidth, 32);

    // Il trasporto sta al centro dello spazio che resta
    x += gap + spare / 2;
    place (playButton, x, 38, 38);
    x += 6;
    place (stopButton, x, 38, 38);
    x += 6;
    place (*recordButton, x, recordWidth, 38);
    x += gap;

    displayArea = juce::Rectangle<int> (x, 0, displayWidth, r.getHeight()).withSizeKeepingCentre (displayWidth, 42);
    auto d = displayArea.reduced (11, 0);
    positionArea = d.removeFromLeft (89);
    d.removeFromLeft (9);
    clockArea = d.removeFromLeft (52).reduced (0, 7);
    d.removeFromLeft (4);
    separatorArea = d.removeFromLeft (1).reduced (0, 8);
    d.removeFromLeft (6);
    auto metre = d.removeFromRight (34).reduced (0, 4);
    bpmArea = metre.removeFromTop (metre.getHeight() / 2);
    timeSigButton.setBounds (metre);
    d.removeFromRight (5);
    tempo.setBounds (d.reduced (0, 6));
    x += displayWidth + gap;

    place (tapButton, x, 40, 34);
    x += gap;

    for (auto* b : { &metronomeButton, &loopButton })
    {
        place (*b, x, iconWidth, 32);
        x += 4;
    }

    captureButton.setVisible (capture);
    automationButton.setVisible (writing);
    quantisationButton.setVisible (quantisation);
    moreButton.setVisible (! (capture && writing && quantisation));

    for (auto* b : { &captureButton, &automationButton })
        if (b->isVisible())
        {
            place (*b, x, iconWidth, 32);
            x += 4;
        }

    if (quantisation)
    {
        x += 5;
        place (quantisationButton, x, 78, 32);
    }

    if (moreButton.isVisible())
        place (moreButton, x, iconWidth, 32);

    const int paletteWidth = shortcut ? 80 : iconWidth;
    x = r.getRight() - paletteWidth;
    place (paletteButton, x, paletteWidth, 32);
}

} // namespace sonora
