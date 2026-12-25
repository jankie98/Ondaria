/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "StatusBar.h"

namespace sonora
{

StatusBar::StatusBar()
{
    audioButton.setOnColours (juce::Colours::transparentBlack, colours::record);
    audioButton.onClick = [this] { if (onShowDiagnostics) onShowDiagnostics(); };
    closeButton.onClick = [this] { showMessage ({}); };
    addAndMakeVisible (audioButton);
    addChildComponent (closeButton);
    setAudio (0.0f, 0.0, false, 0);
}

void StatusBar::showMessage (const juce::String& s)
{
    text = s;
    problem = false;
    shownAt = juce::Time::getMillisecondCounter();
    resized();
    repaint();
}

void StatusBar::showProblem (const juce::String& s)
{
    showMessage (s);
    problem = s.isNotEmpty();
    resized();
    repaint();
}

void StatusBar::setHint (const juce::String& s)
{
    if (std::exchange (hint, s) != s && text.isEmpty())
        repaint();
}

void StatusBar::setProject (const juce::String& name, bool modified)
{
    const auto s = name + (modified ? juce::String::fromUTF8 (" \xc2\xb7 modificato") : juce::String());

    if (std::exchange (project, s) != s)
    {
        resized();
        repaint();
    }
}

void StatusBar::setAudio (float cpu, double latencyMs, bool warning, int interruptions)
{
    audioButton.setToggleState (warning, juce::dontSendNotification);
    audioButton.setButtonText (latencyMs > 0.0 ? "CPU " + juce::String (juce::roundToInt (cpu * 100.0f)) + "%   " + juce::String (juce::roundToInt (latencyMs)) + " ms"
                                               : juce::String ("Scheda audio ferma"));
    audioButton.setTooltip ((latencyMs > 0.0 ? "Carico audio e ritardo tra suonare e sentire" : juce::String ("La scheda audio non risponde"))
                              + ", clic per la diagnostica. "
                              + (interruptions == 0 ? juce::String ("Nessuna interruzione")
                                                    : juce::String (interruptions) + (interruptions == 1 ? " interruzione" : " interruzioni")));
}

void StatusBar::tick()
{
    if (text.isNotEmpty() && ! problem && juce::Time::getMillisecondCounter() - shownAt > 6000)
        showMessage ({});
}

int StatusBar::projectWidth() const
{
    return juce::jmin (300, 4 + juce::roundToInt (juce::GlyphArrangement::getStringWidth (fonts::ui (11.5f), project)));
}

void StatusBar::resized()
{
    auto r = getLocalBounds().withTrimmedTop (1).reduced (14, 0);
    r.removeFromRight (projectWidth() + 10);
    audioButton.setBounds (r.removeFromRight (128).reduced (0, 2));
    closeButton.setVisible (problem);
    closeButton.setBounds (r.removeFromLeft (20).withSizeKeepingCentre (20, 20));
}

void StatusBar::paint (juce::Graphics& g)
{
    g.fillAll (colours::sidebar);
    auto r = getLocalBounds();
    g.setColour (colours::divider);
    g.fillRect (r.removeFromTop (1));

    if (problem)
    {
        g.setColour (colours::record.withAlpha (0.14f));
        g.fillRect (r);
    }

    r.reduce (14, 0);
    g.setFont (fonts::ui (11.5f));
    g.setColour (colours::textMid);
    g.drawText (project, r.removeFromRight (projectWidth()), juce::Justification::centredRight, true);
    r.removeFromRight (150);

    if (problem)
    {
        g.setColour (colours::record);
        g.setFont (fonts::ui (11.5f, fonts::Weight::medium));
        g.drawText (text, r.withTrimmedLeft (26), juce::Justification::centredLeft, true);
    }
    else if (text.isNotEmpty())
    {
        g.drawText (text, r, juce::Justification::centredLeft, true);
    }
    else if (hint.isNotEmpty())
    {
        // "i" cerchiata davanti al suggerimento
        auto icon = r.removeFromLeft (18).toFloat().withSizeKeepingCentre (13.0f, 13.0f);
        g.setColour (colours::textDim);
        g.drawEllipse (icon.reduced (0.5f), 1.0f);
        g.setFont (fonts::ui (11.0f, fonts::Weight::semibold));
        g.drawText ("i", icon, juce::Justification::centred);
        r.removeFromLeft (4);
        g.setFont (fonts::ui (11.5f));
        g.drawText (hint, r, juce::Justification::centredLeft, true);
    }
}

} // namespace sonora
