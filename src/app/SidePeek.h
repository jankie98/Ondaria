/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace sonora
{

/** Come si mostra una colonna laterale: aperta al suo posto, ridotta a una striscia, o
    aperta sopra alle viste finche' il mouse ci resta. */
enum class SidePanel { open, strip, peeking };

/** Apre una colonna ridotta quando il mouse ci passa sopra, e la richiude quando se ne va.
    La usano la libreria e l'elenco di Guitar Studio, che cosi' si comportano allo stesso modo. */
class SidePeek final : private juce::Timer
{
public:
    static constexpr int stripWidth = 44;

    SidePeek (juce::Component& panelToWatch, std::function<void()> whenChanged)
        : panel (panelToWatch), onChange (std::move (whenChanged)) {}

    void setCollapsed (bool b)
    {
        if (b == collapsed)
            return;

        collapsed = b;
        peeking = asked = false;
        ticks = 0;

        // Appena chiusa il mouse e' ancora li': si riapre solo dopo che se n'e' andato
        mustLeave = true;

        if (collapsed)
            startTimer (interval);
        else
            stopTimer();

        onChange();
    }

    bool isCollapsed() const        { return collapsed; }

    SidePanel getState() const      { return ! collapsed ? SidePanel::open : peeking ? SidePanel::peeking : SidePanel::strip; }

    /** La apre senza aspettare il mouse, per cercare da tastiera: si richiude quando si finisce di scrivere. */
    void peek()
    {
        if (collapsed)
        {
            asked = true;
            setPeeking (true);
        }
    }

private:
    static constexpr int interval = 50, ticksToOpen = 3, ticksToClose = 6;

    void setPeeking (bool b)
    {
        ticks = 0;

        if (b != peeking)
        {
            peeking = b;
            asked = asked && b;
            onChange();
        }
    }

    bool isMouseOver() const
    {
        // Conta quello che si vede: un pannello aperto sopra alla colonna la copre
        auto c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
        return panel.isShowing() && c != nullptr && (c == &panel || panel.isParentOf (c))
                && panel.getLocalBounds().contains (panel.getMouseXYRelative());
    }

    bool isTyping() const
    {
        auto text = dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent());
        return text != nullptr && panel.isParentOf (text) && (asked || ! text->isEmpty());
    }

    void timerCallback() override
    {
        const bool pressed = juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown();

        if (! peeking)
        {
            const bool over = isMouseOver();
            mustLeave = mustLeave && over;
            ticks = over && ! mustLeave && ! pressed ? ticks + 1 : 0;

            if (ticks >= ticksToOpen)
                setPeeking (true);

            return;
        }

        // Trascinando un device fuori dalla colonna le tracce sotto devono vedersi subito
        const bool inside = panel.getLocalBounds().contains (panel.getMouseXYRelative());

        if (pressed && ! inside && juce::Desktop::getInstance().getMainMouseSource().isDragging())
            return setPeeking (false);

        // Un menu aperto dalla colonna, o una ricerca, la tengono aperta
        const bool keep = isMouseOver() || (pressed && inside) || isTyping()
                           || juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0;
        ticks = keep ? 0 : ticks + 1;

        if (ticks >= ticksToClose)
            setPeeking (false);
    }

    juce::Component& panel;
    std::function<void()> onChange;
    bool collapsed = false, peeking = false, asked = false, mustLeave = false;
    int ticks = 0;
};

} // namespace sonora
