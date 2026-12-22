/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "DiagnosticsPanel.h"
#include "Animation.h"

namespace sonora
{

namespace dg = diagnostics;

namespace
{
    constexpr int panelWidth = 640;
    constexpr int headerHeight = 64;
    constexpr int rowHeight = 28;
    constexpr int numRows = 9;
    constexpr int eventHeight = 22;
    constexpr int numEvents = 6;
    constexpr int eventsHeader = 34;
    constexpr int footerHeight = 64;
    constexpr int labelWidth = 190;

    juce::String percent (double v)     { return juce::String (juce::roundToInt (v * 100.0)) + "%"; }
}

DiagnosticsPanel::DiagnosticsPanel (dg::Monitor& m) : monitor (m)
{
    setWantsKeyboardFocus (true);

    for (auto* b : { &settingsButton, &reopenButton, &copyButton, &resetButton, &closeButton })
    {
        b->setBaseColour (colours::panel);
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    settingsButton.onClick = [this] { dismiss(); if (onShowSettings) onShowSettings(); };
    reopenButton.onClick = [this] { if (onReopenDevice) onReopenDevice(); };
    resetButton.onClick = [this] { monitor.reset(); refresh(); };
    closeButton.onClick = [this] { dismiss(); };
    copyButton.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (monitor.createReport (juce::Time::getCurrentTime()));

        if (onStatus)
            onStatus ("Rapporto di diagnostica copiato negli appunti");
    };
}

void DiagnosticsPanel::show()
{
    refresh();
    anim::fadeIn (*this, 120);
    toFront (true);
    grabKeyboardFocus();
}

void DiagnosticsPanel::setTest (const juce::String& text, bool running)
{
    testText = text;
    resetButton.setEnabled (! running);
    resetButton.setAlpha (running ? 0.4f : 1.0f);
}

void DiagnosticsPanel::refresh()
{
    reopenButton.setVisible (! monitor.getReading().running);
    repaint();
}

juce::Rectangle<int> DiagnosticsPanel::panelArea() const
{
    auto r = getLocalBounds();
    const int w = juce::jmin (panelWidth, r.getWidth() - 32);
    const int h = headerHeight + numRows * rowHeight + eventsHeader + numEvents * eventHeight + footerHeight;
    return { r.getCentreX() - w / 2, juce::jmax (16, (r.getHeight() - h) / 3), w, h };
}

void DiagnosticsPanel::resized()
{
    auto footer = panelArea().reduced (24, 0).removeFromBottom (footerHeight);
    footer = footer.withSizeKeepingCentre (footer.getWidth(), 32);

    closeButton.setBounds (footer.removeFromRight (80));
    footer.removeFromRight (8);
    resetButton.setBounds (footer.removeFromRight (80));
    footer.removeFromRight (8);
    copyButton.setBounds (footer.removeFromRight (120));
    settingsButton.setBounds (footer.removeFromLeft (140));
    footer.removeFromLeft (8);
    reopenButton.setBounds (footer.removeFromLeft (125));
}

void DiagnosticsPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.45f));

    const auto area = panelArea();
    juce::DropShadow (juce::Colours::black.withAlpha (0.5f), 28, { 0, 10 }).drawForRectangle (g, area);
    g.setColour (colours::panelLight);
    g.fillRoundedRectangle (area.toFloat(), 14.0f);

    const auto& r = monitor.getReading();
    const auto now = juce::Time::getCurrentTime();
    const int interruptions = monitor.getTotalInterruptions();

    auto panel = area.reduced (24, 0);
    panel.removeFromBottom (footerHeight);
    auto header = panel.removeFromTop (headerHeight).reduced (0, 14);

    g.setColour (colours::text);
    g.setFont (fonts::ui (16.0f, fonts::Weight::semibold));
    g.drawText ("Diagnostica audio", header.removeFromTop (20), juce::Justification::centredLeft);

    g.setColour (! r.running || monitor.hadRecentInterruption (now) ? colours::record
                                                                   : (interruptions > 0 ? colours::warning : colours::play));
    g.setFont (fonts::ui (12.0f));
    g.drawText (! r.running ? juce::String::fromUTF8 ("La scheda audio \xc3\xa8 ferma")
                            : interruptions == 0 ? juce::String ("Nessuna interruzione dell'audio")
                            : interruptions == 1 ? juce::String ("1 interruzione dell'audio")
                                                 : juce::String (interruptions) + " interruzioni dell'audio",
                header, juce::Justification::bottomLeft, true);

    if (testText.isNotEmpty())
    {
        g.setColour (colours::textMid);
        g.drawText ("Prova di durata. " + testText, header, juce::Justification::bottomRight, true);
    }

    auto row = [&] (const juce::String& label, const juce::String& value, juce::Colour colour)
    {
        auto line = panel.removeFromTop (rowHeight);
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (12.5f));
        g.drawText (label, line.removeFromLeft (labelWidth), juce::Justification::centredLeft, true);
        g.setColour (colour);
        g.setFont (fonts::mono (12.0f));
        g.drawFittedText (value, line, juce::Justification::centredLeft, 1, 0.8f);
    };

    auto count = [&] (const juce::String& label, dg::Kind kind)
    {
        const int n = monitor.getTotal (kind);
        row (label, juce::String (n), n > 0 ? colours::warning : colours::textMid);
    };

    const juce::String none ("-");
    row ("Scheda", r.running ? r.driver + ", " + r.device : none, colours::textMid);
    row ("Frequenza e buffer", r.running ? juce::String (juce::roundToInt (r.sampleRate)) + " Hz, " + juce::String (r.bufferSize)
                                             + " campioni (" + juce::String (r.latencyMs (r.bufferSize), 1) + " ms)" : none, colours::textMid);
    row ("Latenza dichiarata", r.running ? "ingresso " + juce::String (r.latencyMs (r.inputLatency), 1) + " ms, uscita "
                                             + juce::String (r.latencyMs (r.outputLatency), 1) + " ms" : none, colours::textMid);
    row ("CPU audio", percent (r.cpu) + ", massimo " + percent (monitor.getPeakCpu()),
         monitor.getPeakCpu() > 0.8 ? colours::warning : colours::textMid);

    const bool realtime = dg::isRealtimeAllowed();
    row (juce::String::fromUTF8 ("Priorit\xc3\xa0 in tempo reale"),
         realtime ? "consentita" : "non consentita dal sistema (gruppo realtime)", realtime ? colours::textMid : colours::warning);

    if (r.running && r.driverXruns < 0)
        row ("XRUN del driver", "il driver non li conta", colours::textDim);
    else
        count ("XRUN del driver", dg::Kind::driverXrun);

    count ("Blocchi troppo lenti", dg::Kind::slowBlock);
    count ("Ritardi dei plugin isolati", dg::Kind::lateIsolated);
    count ("Uscita silenziata per carico", dg::Kind::overload);

    auto title = panel.removeFromTop (eventsHeader);
    g.setColour (colours::outline);
    g.fillRect (title.withHeight (1).translated (0, 6));
    g.setColour (colours::textDim);
    g.setFont (fonts::ui (12.0f, fonts::Weight::medium));
    g.drawText ("Ultimi eventi", title.withTrimmedTop (8), juce::Justification::centredLeft);

    const auto& events = monitor.getEvents();

    for (int i = 0; i < juce::jmin (numEvents, (int) events.size()); ++i)
    {
        const auto& e = events[events.size() - 1 - (size_t) i];
        auto line = panel.removeFromTop (eventHeight);
        g.setColour (colours::textDim);
        g.setFont (fonts::mono (11.5f));
        g.drawText (e.first.formatted ("%H:%M:%S"), line.removeFromLeft (74), juce::Justification::centredLeft);
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.0f));
        g.drawFittedText (dg::describe (e), line, juce::Justification::centredLeft, 1, 0.8f);
    }
}

void DiagnosticsPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! panelArea().contains (e.getPosition()))
        dismiss();
}

bool DiagnosticsPanel::keyPressed (const juce::KeyPress& key)
{
    if (key != juce::KeyPress::escapeKey)
        return false;

    dismiss();
    return true;
}

} // namespace sonora
