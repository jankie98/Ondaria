/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "TopBar.h"
#include "RecordingUI.h"
#include "Dots.h"
#include "MidiMapView.h"
#include "Surface.h"
#include "session/Automation.h"
#include "session/Session.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    constexpr int iconWidth = 32;
}

//==============================================================================
/** Il punto rosso, con scritto dove finisce la registrazione. */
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
        return 40 + juce::roundToInt (juce::GlyphArrangement::getStringWidth (font(), "Arrangement"));
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto r = getLocalBounds().toFloat();
        const bool on = getToggleState();
        surface::raised (g, r, metrics::radius, highlighted, down, on ? colours::record : juce::Colour());

        const auto colour = on ? theme::textOn (colours::record) : colours::record;
        // Senza posto per il nome resta il punto: la destinazione si legge nel suggerimento
        if (getWidth() < getBestWidth())
        {
            g.setColour (colour.withMultipliedAlpha (on && ! recordingui::blinkOn() ? 0.35f : 1.0f));
            g.fillEllipse (r.withSizeKeepingCentre (12.0f, 12.0f));
            return;
        }

        const float width = juce::GlyphArrangement::getStringWidth (font(), target);
        auto content = r.withTrimmedBottom (1.0f).withSizeKeepingCentre (17.0f + width, r.getHeight());
        g.setColour (colour.withMultipliedAlpha (on && ! recordingui::blinkOn() ? 0.35f : 1.0f));
        g.fillEllipse (content.removeFromLeft (10.0f).withSizeKeepingCentre (10.0f, 10.0f));
        g.setColour (on ? colour : colours::text);
        g.setFont (font());
        g.drawText (target, content.withTrimmedLeft (7.0f).expanded (2.0f, 0.0f), juce::Justification::centredLeft, false);
    }

private:
    static juce::Font font()                                { return fonts::ui (12.5f, fonts::Weight::medium); }

    juce::String target { "Arrangement" };
};

//==============================================================================
/** Una scritta del display che si preme. Con un suggerimento, sotto il mouse mostra cosa fa. */
class TopBar::DisplayButton final : public juce::Button
{
public:
    DisplayButton (const juce::String& name, juce::Justification j, const juce::String& hint = {})
        : juce::Button (name), justification (j), hoverText (hint)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void setText (const juce::String& t)
    {
        if (std::exchange (text, t) != t)
            repaint();
    }

    const juce::String& getText() const     { return text; }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto r = getLocalBounds().toFloat();

        if (highlighted || down)
        {
            g.setColour (colours::displayText.withAlpha (down ? 0.14f : 0.07f));
            g.fillRoundedRectangle (r, 4.0f);
        }

        const auto& shown = highlighted && hoverText.isNotEmpty() ? hoverText : text;
        dots::text (g, shown, r, DragNumber::displayPitch, colours::displayWarm, justification, juce::Colour());
    }

private:
    juce::Justification justification;
    juce::String text, hoverText;
};

//==============================================================================
TopBar::TopBar (te::Engine& e)
    : engine (e), recordButton (std::make_unique<RecordButton>()),
      positionButton (std::make_unique<DisplayButton> ("Posizione", juce::Justification::centred)),
      tapButton (std::make_unique<DisplayButton> ("Batti il tempo", juce::Justification::centredLeft, "TAP")),
      timeSigButton (std::make_unique<DisplayButton> ("Metro", juce::Justification::centred))
{
    menuButton.onClick = [this] { if (onShowMenu) onShowMenu(); };

    for (auto* b : { &sessionButton, &arrangementButton, &guitarButton })
    {
        b->setOnTint (colours::accent);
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
                     &loopButton, &metronomeButton, &moreButton, &paletteButton })
        b->setIconSize (15.0f);

    // Un fondo solo al trasporto: il resto si accende sotto il mouse
    for (auto* b : { &playButton, &stopButton })
        b->setDrawsBackground (true);

    undoButton.onClick = [this] { if (edit != nullptr) edit->undo(); };
    redoButton.onClick = [this] { if (edit != nullptr) edit->redo(); };

    playButton.setIconColour (colours::text);
    playButton.setActiveColour (colours::play);
    playButton.onClick = [this] { if (onTogglePlay) onTogglePlay(); };
    stopButton.setIconColour (colours::text);
    stopButton.setIconSize (12.0f);
    stopButton.onClick = [this] { if (onStop) onStop(); };

    recordButton->onClick = [this] { if (onRecord) onRecord(); };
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

    tempo.setOnDisplay();
    tempo.onChange = [this] (double bpm)
    {
        if (edit != nullptr)
        {
            edit->getUndoManager().beginNewTransaction ("Tempo");
            edit->tempoSequence.getTempos()[0]->setBpm (bpm);
        }
    };

    positionButton->onClick = [this] { showClock = ! showClock; timerCallback(); };

    tapButton->setText ("BPM");
    tapButton->setTooltip ("Batti il tempo: almeno tre clic a ritmo");
    tapButton->setTriggeredOnMouseDown (true);
    tapButton->onClick = [this] { tap(); };

    timeSigButton->setTooltip ("Metro del brano");
    timeSigButton->onClick = [this] { showTimeSigMenu(); };

    quantisationButton.setBaseColour (colours::panel);
    quantisationButton.setTooltip ("Quantizzazione del lancio delle clip: aspettano l'inizio di questa misura");
    quantisationButton.onClick = [this] { quantisationMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&quantisationButton)); };

    paletteButton.onClick = [this] { if (onShowCommandPalette) onShowCommandPalette(); };
    moreButton.setActiveColour (colours::record);
    moreButton.onClick = [this] { showHiddenMenu(); };

    for (auto* c : std::initializer_list<juce::Component*> { &menuButton, &undoButton, &redoButton, &playButton, &stopButton,
                                                             recordButton.get(), &captureButton, &automationButton, &loopButton, &metronomeButton,
                                                             &tempo, &quantisationButton, &paletteButton, &moreButton, positionButton.get(),
                                                             tapButton.get(), timeSigButton.get() })
        addAndMakeVisible (c);

    // Le viste no: mentre si associa bisogna poterle cambiare. Stanno tra gli "Altri comandi"
    for (auto& [component, command] : std::initializer_list<std::pair<juce::Component*, const char*>>
             { { &playButton, "play" }, { &stopButton, "stop" }, { recordButton.get(), "record" }, { &captureButton, "capture" },
               { &automationButton, "automation" }, { &loopButton, "loop" }, { &metronomeButton, "metronome" }, { &undoButton, "undo" },
               { &redoButton, "redo" }, { &tempo, "tempo" }, { tapButton.get(), "tap" } })
        midiui::mark (*component, midimap::targets::command (command));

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
    view = v;
    resized();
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

void TopBar::layoutTempo()
{
    tempoColumns = dots::columnsFor (tempo.getDisplayText());
    const int shift = juce::roundToInt ((float) (tempoColumns - dots::columnsFor (tapButton->getText())) * DragNumber::displayPitch / 2.0f);
    auto r = tempoArea;
    tempo.setBounds (r.removeFromLeft (tempoArea.getWidth() / 2 + shift - 4));
    r.removeFromLeft (8);
    tapButton->setBounds (r.withWidth (juce::jmin (r.getWidth(), 54)));
}

void TopBar::timerCallback()
{
    juce::String position ("01.1.1");

    if (edit != nullptr)
    {
        auto& t = edit->getTransport();
        auto& ts = edit->tempoSequence;
        const auto bb = ts.toBarsAndBeats (t.getPosition());
        const double seconds = std::max (0.0, t.getPosition().inSeconds());
        const auto bars = juce::String (bb.bars + 1).paddedLeft ('0', 2) + "." + juce::String (bb.getWholeBeats() + 1) + "."
                              + juce::String ((int) (bb.getFractionalBeats().inBeats() * 4.0) + 1);
        const auto clock = juce::String ((int) seconds / 60).paddedLeft ('0', 2) + ":"
                              + juce::String (std::fmod (std::floor (seconds * 10.0) / 10.0, 60.0), 1).paddedLeft ('0', 4);
        position = showClock ? clock : bars;
        positionButton->setTooltip (showClock ? "Tempo trascorso, " + bars + " in battute. Clic per le battute"
                                              : "Battuta, movimento e sedicesimo, " + clock + " di tempo. Clic per il tempo");

        const bool recording = isRecording != nullptr && isRecording();
        playButton.setToggleState (t.isPlaying(), juce::dontSendNotification);
        recordButton->setToggleState (recording, juce::dontSendNotification);

        if (getRecordTarget != nullptr)
            recordButton->setTarget (getRecordTarget());

        if (getRecordHint != nullptr)
            recordButton->setTooltip (getRecordHint());

        if (recording)
            recordButton->repaint();        // il punto lampeggia

        // Si colora quando c'e' qualcosa di appena suonato da catturare: non e' uno stato, quindi non si riempie
        if (const bool can = canCapture != nullptr && canCapture(); std::exchange (capturable, can) != can)
            captureButton.setIconColour (can ? colours::accent : colours::textMid);

        // In Guitar Studio il pulsante e' nel menu "...": il colore passa a lui
        if (const bool hint = capturable && ! captureButton.isVisible(); std::exchange (moreHint, hint) != hint)
        {
            moreButton.setIconColour (hint ? colours::accent : colours::textMid);
            moreButton.setTooltip (hint ? juce::String::fromUTF8 ("C'\xc3\xa8 qualcosa da catturare: quello che hai appena suonato") : moreButton.getName());
        }

        automationButton.setToggleState (automation::isWriting (*edit), juce::dontSendNotification);
        loopButton.setToggleState (t.looping.get(), juce::dontSendNotification);
        metronomeButton.setToggleState (edit->clickTrackEnabled.get(), juce::dontSendNotification);
        undoButton.setEnabled (edit->getUndoManager().canUndo());
        redoButton.setEnabled (edit->getUndoManager().canRedo());

        if (! tempo.isMouseButtonDown())
            tempo.setValue (ts.getTempos()[0]->getBpm(), juce::dontSendNotification);

        if (dots::columnsFor (tempo.getDisplayText()) != tempoColumns)
            layoutTempo();

        auto& sig = *ts.getTimeSigs()[0];
        timeSigButton->setText (juce::String (sig.numerator.get()) + "/" + juce::String (sig.denominator.get()));
        quantisation = session::getQuantisationNames()[(int) edit->getLaunchQuantisation().type.get()];
        quantisationButton.setButtonText (longQuantisation ? "Lancio: " + quantisation : quantisation);

        // Una scrittura accesa si deve vedere anche dove il suo pulsante non c'e'
        moreButton.setToggleState (automationButton.getToggleState() && ! automationButton.isVisible(), juce::dontSendNotification);
    }

    positionButton->setText (position);
}

void TopBar::showTimeSigMenu()
{
    if (edit == nullptr)
        return;

    juce::PopupMenu m;

    for (auto s : { "2/4", "3/4", "4/4", "5/4", "6/8", "7/8", "12/8" })
        m.addItem (s, true, timeSigButton->getText() == s, [this, s]
        {
            if (edit != nullptr)
            {
                edit->getUndoManager().beginNewTransaction ("Metro");
                edit->tempoSequence.getTimeSigs()[0]->setStringTimeSig (s);
            }
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (timeSigButton.get()));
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
        m.addSubMenu ("Quantizzazione del lancio: " + quantisation, quantisationMenu());

    if (! automationButton.isVisible())
        m.addItem ("Scrivi automazioni", true, automation::isWriting (*edit), [this] { toggleAutomation(); });

    if (! captureButton.isVisible())
        m.addItem ("Cattura quello che hai appena suonato", capturable, false, [this] { if (onCapture) onCapture(); });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moreButton));
}

//==============================================================================
void TopBar::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    surface::well (g, sessionButton.getBounds().getUnion (guitarButton.getBounds()).expanded (3).toFloat(), 9.0f);

    // Display: posizione, tempo del brano, metro
    surface::display (g, displayArea.toFloat(), 9.0f);
    g.setColour (colours::displayDim.withAlpha (0.25f));

    for (auto& s : separators)
        g.fillRect (s);
}

void TopBar::resized()
{
    const auto r = getLocalBounds().withTrimmedBottom (1).reduced (12, 0);
    auto place = [&] (juce::Component& c, int& x, int width, int height)
    {
        c.setBounds (juce::Rectangle<int> (x, 0, width, r.getHeight()).withSizeKeepingCentre (width, height));
        x += width;
    };

    // Tre gruppi: il trasporto col display, le viste, il resto. Le viste stanno sempre a meta' finestra
    constexpr int displayWidth = 270, groupGap = 11, zoneGap = 16, playWidth = 35;

    // Cede chi non ci sta fra il bordo e le viste. A sinistra il nome sul pulsante di registrazione;
    // a destra la parola "Lancio", poi i comandi della vista, che passano in "...". Per ultimi
    // i nomi delle viste
    bool recordNamed = true, named = true, tools = true, names = true;
    const auto viewsWidth = [&] { return 3 + (names ? 86 + 114 + 120 : 3 * 40) + 2 * 2 + 3; };
    const auto recordWidth = [&] { return recordNamed ? RecordButton::getBestWidth() : playWidth; };
    const auto leftWidth = [&] { return iconWidth + groupGap + 3 + 2 * (playWidth + 2) + recordWidth() + 3 + groupGap + displayWidth; };

    // Lo spazio dei comandi della vista e' lo stesso in tutte: cambiando vista non si sposta niente
    const auto toolsWidth = [&] { return tools ? groupGap + (named ? 126 : 78) + 4 + iconWidth : 0; };
    const auto rightWidth = [&] { return toolsWidth() + 3 + 2 * iconWidth + 2 + 3 + groupGap + 4 * iconWidth + 3 * 2; };
    const auto sideWidth = [&] { return (r.getWidth() - viewsWidth()) / 2 - zoneGap; };

    for (auto* option : { &recordNamed, &names })
        if (leftWidth() > sideWidth())
            *option = false;

    for (auto* option : { &named, &tools })
        if (rightWidth() > sideWidth())
            *option = false;

    int x = r.getX();
    place (menuButton, x, iconWidth, 32);
    x += groupGap + 3;
    place (playButton, x, playWidth, 32);
    x += 2;
    place (stopButton, x, playWidth, 32);
    x += 2;
    place (*recordButton, x, recordWidth(), 32);
    x += 3 + groupGap;

    displayArea = juce::Rectangle<int> (x, 0, displayWidth, r.getHeight()).withSizeKeepingCentre (displayWidth, 38);
    auto d = displayArea.reduced (6, 4);
    const auto separate = [&d] { d.removeFromLeft (6); auto line = d.removeFromLeft (1).reduced (0, 4); d.removeFromLeft (6); return line; };
    positionButton->setBounds (d.removeFromLeft (76));
    separators[0] = separate();
    tempoArea = d.removeFromLeft (110);
    layoutTempo();
    separators[1] = separate();
    timeSigButton->setBounds (d);

    x = (getWidth() - viewsWidth()) / 2 + 3;
    place (sessionButton, x, names ? 86 : 40, 32);
    x += 2;
    place (arrangementButton, x, names ? 114 : 40, 32);
    x += 2;
    place (guitarButton, x, names ? 120 : 40, 32);

    // Da destra: palette, altri comandi, ripeti, annulla, poi loop e metronomo, poi i comandi della vista
    x = r.getRight();
    const auto placeBack = [&] (juce::Component& c, int width) { x -= width; int at = x; place (c, at, width, 32); x -= 2; };

    for (auto* b : { &paletteButton, &moreButton, &redoButton, &undoButton })
        placeBack (*b, iconWidth);

    x -= groupGap + 1;

    for (auto* b : { &loopButton, &metronomeButton })
        placeBack (*b, iconWidth);

    x -= groupGap + 1;
    const bool inSession = view == View::session, inArrangement = view == View::arrangement;
    captureButton.setVisible (tools && (inSession || inArrangement));
    automationButton.setVisible (tools && inArrangement);
    quantisationButton.setVisible (tools && inSession);

    if (captureButton.isVisible())
        placeBack (captureButton, iconWidth);

    if (automationButton.isVisible())
        placeBack (automationButton, iconWidth);

    if (quantisationButton.isVisible())
    {
        x -= 2;
        placeBack (quantisationButton, named ? 126 : 78);
    }

    longQuantisation = named;
    timerCallback();
    repaint();
}

} // namespace sonora
