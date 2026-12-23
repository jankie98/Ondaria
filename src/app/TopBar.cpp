/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "TopBar.h"
#include "session/Automation.h"
#include "session/Session.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    constexpr int logoWidth = 150, markWidth = 72;         // con e senza il nome
    constexpr int iconOnly = 32;                           // larghezza della ricerca ridotta all'icona
    constexpr int narrowWidth = 1290;                      // sotto, resta solo il simbolo
}

TopBar::TopBar (te::Engine& e) : engine (e)
{
    menuButton.onClick = [this] { if (onShowMenu) onShowMenu(); };

    for (auto* b : { &sessionButton, &arrangementButton, &guitarButton })
    {
        b->setOnColours (colours::hover, colours::text);
        addAndMakeVisible (b);
    }

    sessionButton.setTooltip ("Session view: clip in griglia da lanciare (Tab per cambiare vista)");
    arrangementButton.setTooltip ("Arrangement: il brano sulla linea del tempo (Tab per cambiare vista)");
    sessionButton.onClick = [this] { setView (View::session); if (onViewChanged) onViewChanged (View::session); };
    arrangementButton.onClick = [this] { setView (View::arrangement); if (onViewChanged) onViewChanged (View::arrangement); };
    guitarButton.setTooltip ("Guitar Studio: collega la chitarra e suona (Tab per cambiare vista)");
    guitarButton.onClick = [this] { setView (View::guitar); if (onViewChanged) onViewChanged (View::guitar); };
    setView (View::session);

    undoButton.onClick = [this] { if (edit != nullptr) edit->undo(); };
    redoButton.onClick = [this] { if (edit != nullptr) edit->redo(); };

    playButton.setActiveColour (colours::play);
    playButton.onClick = [this] { if (onTogglePlay) onTogglePlay(); };
    stopButton.onClick = [this] { if (onStop) onStop(); };

    recordButton.setIconColour (colours::record.withAlpha (0.7f));
    recordButton.setActiveColour (colours::record);
    recordButton.onClick = [this] { if (onRecord) onRecord(); };
    captureButton.setActiveColour (colours::accent);
    captureButton.setClickingTogglesState (false);
    captureButton.onClick = [this] { if (onCapture) onCapture(); };

    automationButton.setActiveColour (colours::record);
    automationButton.setClickingTogglesState (false);
    automationButton.onClick = [this]
    {
        if (edit != nullptr)
            automation::setWriting (*edit, ! automation::isWriting (*edit));
    };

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

    tempo.onChange = [this] (double bpm)
    {
        if (edit != nullptr)
        {
            edit->getUndoManager().beginNewTransaction ("Tempo");
            edit->tempoSequence.getTempos()[0]->setBpm (bpm);
        }
    };

    timeSigButton.setBaseColour (colours::panel);
    timeSigButton.setTooltip ("Metro");
    timeSigButton.onClick = [this] { showTimeSigMenu(); };

    quantisationButton.setBaseColour (colours::panel);
    quantisationButton.setTooltip ("Quantizzazione del lancio delle clip");
    quantisationButton.onClick = [this] { showQuantisationMenu(); };

    paletteButton.setBaseColour (colours::panel);
    paletteButton.setTooltip ("Palette comandi (Ctrl+K)");
    paletteButton.onClick = [this] { if (onShowCommandPalette) onShowCommandPalette(); };

    for (auto* c : std::initializer_list<juce::Component*> { &menuButton, &undoButton, &redoButton, &playButton, &stopButton,
                                                             &recordButton, &captureButton, &automationButton, &loopButton, &metronomeButton, &tempo,
                                                             &timeSigButton, &quantisationButton, &paletteButton, &cpuButton })
        addAndMakeVisible (c);

    cpuButton.setOnColours (juce::Colours::transparentBlack, colours::record);
    cpuButton.onClick = [this] { if (onShowDiagnostics) onShowDiagnostics(); };
    setAudioWarning (false, 0);

    startTimerHz (20);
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

void TopBar::timerCallback()
{
    auto cpu = "CPU " + juce::String (juce::roundToInt (engine.getDeviceManager().getCpuUsage() * 100.0)) + "%";
    juce::String position = "1. 1. 1";

    if (edit != nullptr)
    {
        auto& t = edit->getTransport();
        auto& ts = edit->tempoSequence;
        const auto bb = ts.toBarsAndBeats (t.getPosition());
        position = juce::String (bb.bars + 1) + ". " + juce::String (bb.getWholeBeats() + 1) + ". "
                    + juce::String ((int) (bb.getFractionalBeats().inBeats() * 4.0) + 1);

        playButton.setToggleState (t.isPlaying(), juce::dontSendNotification);
        recordButton.setToggleState (isRecording != nullptr && isRecording(), juce::dontSendNotification);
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
        timeSigButton.setButtonText (juce::String (sig.numerator.get()) + "/" + juce::String (sig.denominator.get()));
        quantisationButton.setButtonText (session::getQuantisationNames()[(int) edit->getLaunchQuantisation().type.get()]);
    }

    if (cpu != cpuButton.getButtonText())
        cpuButton.setButtonText (cpu);

    if (position != positionText)
    {
        positionText = position;
        repaint();
    }
}

void TopBar::setAudioWarning (bool recent, int total)
{
    cpuButton.setToggleState (recent, juce::dontSendNotification);
    cpuButton.setTooltip (total == 0 ? juce::String ("Diagnostica audio: nessuna interruzione")
                                     : "Diagnostica audio: " + juce::String (total) + (total == 1 ? " interruzione" : " interruzioni"));
}

void TopBar::showTimeSigMenu()
{
    if (edit == nullptr)
        return;

    juce::PopupMenu m;

    for (auto s : { "2/4", "3/4", "4/4", "5/4", "6/8", "7/8", "12/8" })
        m.addItem (s, [this, s]
        {
            if (edit != nullptr)
            {
                edit->getUndoManager().beginNewTransaction ("Metro");
                edit->tempoSequence.getTimeSigs()[0]->setStringTimeSig (s);
            }
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&timeSigButton));
}

void TopBar::showQuantisationMenu()
{
    if (edit == nullptr)
        return;

    juce::PopupMenu m;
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
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&quantisationButton));
}

void TopBar::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    g.setColour (colours::divider);
    g.fillRect (getLocalBounds().removeFromBottom (1));

    // Logo di Ondaria: un'onda in un cerchio, come l'icona.
    const bool narrow = getWidth() < narrowWidth;
    auto logo = getLocalBounds().reduced (12, 0).removeFromLeft (narrow ? markWidth : logoWidth).withTrimmedLeft (40);
    auto mark = logo.removeFromLeft (22).withSizeKeepingCentre (20, 20).toFloat();
    g.setColour (colours::accent);
    g.drawEllipse (mark.reduced (1.0f), 1.8f);
    juce::Path wave;
    wave.startNewSubPath (mark.getX() + 5.0f, mark.getCentreY() + 2.0f);
    wave.quadraticTo (mark.getX() + 7.5f, mark.getY() + 4.0f, mark.getCentreX(), mark.getCentreY());
    wave.quadraticTo (mark.getRight() - 7.5f, mark.getBottom() - 4.0f, mark.getRight() - 5.0f, mark.getCentreY() - 2.0f);
    // Stesso gradiente dell'icona dell'app.
    g.setGradientFill (juce::ColourGradient::horizontal (juce::Colour (0xff5ee6d0), mark.getX() + 4.0f,
                                                         juce::Colour (0xffc08cff), mark.getRight() - 4.0f));
    g.strokePath (wave, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (colours::text);
    logo.removeFromLeft (8);
    g.setFont (fonts::ui (14.0f, fonts::Weight::semibold));

    if (! narrow)
        g.drawText ("Ondaria", logo, juce::Justification::centredLeft);

    // Contenitore delle viste
    auto views = sessionButton.getBounds().getUnion (guitarButton.getBounds()).expanded (3);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (views.toFloat(), 8.0f);

    // Posizione
    auto pos = juce::Rectangle<int> (tempo.getX() - 104, tempo.getY(), 98, tempo.getHeight());
    g.fillRoundedRectangle (pos.toFloat(), metrics::radius);
    g.setColour (colours::text);
    g.setFont (fonts::mono (13.0f));
    g.drawText (positionText, pos, juce::Justification::centred);
}

void TopBar::paintOverChildren (juce::Graphics& g)
{
    // Icona della palette e scorciatoia
    auto pr = paletteButton.getBounds();
    const bool showShortcut = pr.getWidth() > iconOnly;
    icons::draw (g, icons::search(), pr.removeFromLeft (30).withSizeKeepingCentre (13, 13).toFloat(), colours::textDim);

    if (! showShortcut)
        return;

    auto shortcut = pr.removeFromRight (52).withSizeKeepingCentre (44, 18);
    g.setColour (colours::panelLight);
    g.fillRoundedRectangle (shortcut.toFloat(), 4.0f);
    g.setColour (colours::textMid);
    g.setFont (fonts::mono (10.5f));
    g.drawText ("Ctrl K", shortcut, juce::Justification::centred);
}

void TopBar::resized()
{
    auto r = getLocalBounds().reduced (12, 10);
    menuButton.setBounds (r.removeFromLeft (32));
    r.removeFromLeft ((getWidth() < narrowWidth ? markWidth : logoWidth) - 32);

    auto viewsArea = r.removeFromLeft (76 + 102 + 112 + 2 * 2 + 2 * 3).reduced (3);
    sessionButton.setBounds (viewsArea.removeFromLeft (76));
    viewsArea.removeFromLeft (2);
    arrangementButton.setBounds (viewsArea.removeFromLeft (102));
    viewsArea.removeFromLeft (2);
    guitarButton.setBounds (viewsArea.removeFromLeft (112));

    r.removeFromLeft (12);
    undoButton.setBounds (r.removeFromLeft (32));
    redoButton.setBounds (r.removeFromLeft (32));

    cpuButton.setBounds (r.removeFromRight (68).withSizeKeepingCentre (68, 24));
    r.removeFromRight (4);
    // Gruppo centrale: trasporto, posizione, tempo, metro, quantizzazione
    int groupWidth = 7 * 34 + 12 + 104 + 112 + 6 + 52 + 6 + 96;

    // Quando manca spazio la ricerca si riduce all'icona, poi cedono quantizzazione e metro: il trasporto resta intero
    int paletteWidth = juce::jlimit (iconOnly, 300, r.getWidth() - groupWidth - 8);

    if (paletteWidth < 130)
        paletteWidth = iconOnly;

    paletteButton.setBounds (r.removeFromRight (paletteWidth));
    paletteButton.setButtonText (paletteWidth > 240 ? "Cerca azioni, device, plugin" : paletteWidth > iconOnly ? "Cerca" : "");

    const bool showQuantisation = r.getWidth() >= groupWidth;
    groupWidth -= showQuantisation ? 0 : 6 + 96;
    const bool showTimeSig = r.getWidth() >= groupWidth;
    groupWidth -= showTimeSig ? 0 : 6 + 52;
    quantisationButton.setVisible (showQuantisation);
    timeSigButton.setVisible (showTimeSig);

    auto group = r.withSizeKeepingCentre (juce::jmin (groupWidth, r.getWidth()), r.getHeight());

    for (auto* b : { &playButton, &stopButton, &recordButton, &captureButton, &automationButton, &loopButton, &metronomeButton })
        b->setBounds (group.removeFromLeft (34));

    group.removeFromLeft (12 + 104);
    tempo.setBounds (group.removeFromLeft (112));
    group.removeFromLeft (6);
    timeSigButton.setBounds (group.removeFromLeft (52));
    group.removeFromLeft (6);
    quantisationButton.setBounds (group.removeFromLeft (96));
}

} // namespace sonora
