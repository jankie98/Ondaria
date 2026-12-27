/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "Theme.h"

namespace sonora
{

/** Componenti grandi (arrangement, slot, piano roll) che spiegano cosa si puo' fare
    nel punto sotto il mouse. Il suggerimento compare nella barra di stato, senza
    finestrelle: le finestrelle restano per i pulsanti. */
struct HintProvider
{
    virtual ~HintProvider() = default;

    /** Suggerimento per il punto (coordinate del componente); vuoto se non c'e'. */
    virtual juce::String getHintAt (juce::Point<int>) = 0;
};

/** Suggerimento per il componente sotto il mouse dentro root: prima un HintProvider,
    poi il tooltip di un pulsante (risalendo ai genitori). */
inline juce::String hintUnderMouse (juce::Component& root)
{
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    auto* c = source.getComponentUnderMouse();

    if (c == nullptr || ! (c == &root || root.isParentOf (c)))
        return {};

    for (; c != nullptr && c != root.getParentComponent(); c = c->getParentComponent())
    {
        if (auto hp = dynamic_cast<HintProvider*> (c))
            if (auto h = hp->getHintAt (c->getLocalPoint (nullptr, source.getScreenPosition()).roundToInt()); h.isNotEmpty())
                return h;

        if (auto tc = dynamic_cast<juce::TooltipClient*> (c))
            if (auto t = tc->getTooltip(); t.isNotEmpty())
                return t;
    }

    return {};
}

/** Icone vettoriali disegnate a tratto, in un riquadro 0..1. */
struct Icon
{
    juce::Path path;
    bool filled = false;   ///< true: riempita, false: disegnata a tratto
};

namespace icons
{
    Icon play();
    Icon stop();
    Icon record();
    Icon search();
    Icon plus();
    Icon undo();
    Icon redo();
    Icon metronome();
    Icon keyboard();
    Icon menu();
    Icon close();
    Icon power();
    Icon folder();
    Icon loop();
    Icon capture();
    Icon automation();
    Icon chevron (int direction);       ///< -1 sinistra, 1 destra, 0 giu'
    Icon chevronUp();
    Icon headphones();
    Icon expand();                      ///< schermo intero
    Icon miniWindow();                  ///< finestra piccola
    Icon pin();

    // Le tre viste
    Icon session();                     ///< griglia di clip
    Icon arrangement();                 ///< clip sfalsate sulla linea del tempo
    Icon guitar();
    Icon layers();                      ///< fogli uno sull'altro: un gruppo di tracce

    // Menu laterale: sezioni e categorie
    Icon star();
    Icon clock();
    Icon devices();
    Icon plug();
    Icon samples();
    Icon amp();
    Icon distortion();
    Icon dynamics();
    Icon equaliser();
    Icon modulation();
    Icon space();
    Icon knob();

    Icon command();                     ///< cursore di un terminale: la palette comandi
    Icon more();                        ///< tre puntini
    Icon microphone();
    Icon split();                       ///< onda tagliata in due
    Icon duplicate();
    Icon swap();                    ///< due frecce opposte: la stessa cosa in un altro modo
    Icon copy();
    Icon paste();
    Icon mute();                        ///< altoparlante barrato
    Icon trash();
    Icon save();                        ///< freccia che scende su una riga
    Icon check();
    Icon settings();                    ///< due cursori
    Icon sidePanel();                   ///< finestra con la colonna a sinistra: la libreria

    /** Disegna un'icona nel rettangolo dato. */
    void draw (juce::Graphics&, const Icon&, juce::Rectangle<float>, juce::Colour);
}

//==============================================================================
/** Pulsante piatto con icona: sfondo solo al passaggio del mouse o se attivo. */
class IconButton : public juce::Button
{
public:
    IconButton (const juce::String& name, Icon icon);

    void setIcon (Icon i)                           { icon = std::move (i); repaint(); }
    void setIconColour (juce::Colour c)             { iconColour = c; repaint(); }
    void setActiveColour (juce::Colour c)           { activeColour = c; repaint(); }
    void setDrawsBackground (bool b)                { drawsBackground = b; repaint(); }
    void setRadius (float r)                        { radius = r; repaint(); }
    void setLed (bool b)                            { led = b; repaint(); }         ///< una spia invece dell'icona
    void setIconSize (float s)                      { iconSize = s; repaint(); }    ///< 0: in proporzione al pulsante

    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    Icon icon;
    bool drawsBackground = false, led = false;
    float iconSize = 0.0f, radius = metrics::radius;
    juce::Colour iconColour { colours::textMid }, activeColour { colours::accent };
};

//==============================================================================
/** Bordo di un pannello che si trascina per cambiarne la misura. Doppio clic: misura di partenza. */
class ResizeHandle final : public juce::Component,
                           public juce::SettableTooltipClient
{
public:
    /** Il lato del pannello su cui sta la presa. */
    enum class Edge { right, top };

    explicit ResizeHandle (Edge);

    std::function<int()> getExtent;
    std::function<void (int)> setExtent;         ///< 0 = misura di partenza
    std::function<void()> onFinished;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override          { repaint(); }
    void mouseExit (const juce::MouseEvent&) override           { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    const Edge edge;
    int sizeAtStart = 0;
    bool moved = false;
};

//==============================================================================
/** Pulsante di testo piatto (es. "Session", "M", "S"), con stato attivo colorato. */
class FlatButton : public juce::Button
{
public:
    explicit FlatButton (const juce::String& buttonText, float initialFontSize = 12.5f);

    void setOnColours (juce::Colour background, juce::Colour textColour)   { onBackground = background; onText = textColour; repaint(); }
    /** Acceso prende una tinta del colore, con scritta e icona dello stesso, come un IconButton. */
    void setOnTint (juce::Colour c)                                  { onTint = c; repaint(); }
    void setBaseColour (juce::Colour c)                              { baseColour = c; repaint(); }
    void setFontSize (float s)                                       { fontSize = s; repaint(); }
    /** Colore del testo da spento, per esempio sopra un display. */
    void setTextColour (juce::Colour c)                              { offText = c; repaint(); }

    /** Icona davanti al testo; se il pulsante e' troppo stretto resta solo lei. */
    void setIcon (Icon i)                                            { icon = std::move (i); repaint(); }

    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    float fontSize;
    Icon icon;
    juce::Colour baseColour { juce::Colours::transparentBlack };
    juce::Colour onBackground { colours::hover }, onText { colours::text }, offText { colours::textMid }, onTint;
};

//==============================================================================
/** Numero modificabile trascinando in verticale; doppio clic per scriverlo. */
class DragNumber final : public juce::Component
{
public:
    DragNumber (double minValue, double maxValue, double step, int decimals, juce::String suffix = {});

    void setValue (double, juce::NotificationType = juce::sendNotificationSync);
    double getValue() const     { return value; }

    std::function<void (double)> onChange;

    /** Per i valori che non si leggono come numeri (es. le note). Vanno date insieme:
        fromText riceve quello che si e' scritto, e torna niente se non ha senso. */
    std::function<juce::String (double)> toText;
    std::function<std::optional<double> (const juce::String&)> fromText;

    /** Cifre a puntini, senza fondo ne' unita': per stare dentro un display. */
    void setOnDisplay()                          { onDisplay = true; repaint(); }
    static constexpr float displayPitch = 2.0f;        ///< intero: i puntini cadono sui pixel a ogni scala

    /** Il valore come si legge sul display. */
    juce::String getDisplayText() const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override      { repaint(); }
    void mouseExit (const juce::MouseEvent&) override       { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    double minValue, maxValue, step, value = 0, dragStartValue = 0;
    int decimals;
    bool onDisplay = false;
    juce::String suffix;
    std::unique_ptr<juce::TextEditor> editor;
};

//==============================================================================
/** Misuratore di livello stereo a puntini, collegato a un LevelMeasurer.
    Verde, giallo da -12 dB, rosso sopra lo zero; un puntino tiene il picco. */
class LevelMeter final : public juce::Component,
                         private juce::Timer
{
public:
    LevelMeter();
    ~LevelMeter() override;

    /** Collega il misuratore (nullptr per scollegarlo). */
    void setMeasurer (tracktion::LevelMeasurer*);

    /** Il misuratore e' gia' stato distrutto (per esempio con il contesto di
        riproduzione): lo dimentica senza toccarlo. */
    void forgetMeasurer()                       { measurer = nullptr; }

    /** Una barra sola: il canale piu' forte. */
    void setMono (bool b)                       { mono = b; repaint(); }
    void setHorizontal (bool b)                 { horizontal = b; repaint(); }

    /** Il livello mostrato adesso, il piu' alto dei canali. */
    float getLevelDb() const                    { return juce::jmax (levels[0], levels[1]); }

    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    float pitch() const;
    int dotsFor (float db) const;

    tracktion::LevelMeasurer* measurer = nullptr;
    tracktion::LevelMeasurer::Client client;
    float levels[2] { -100.0f, -100.0f };
    float peaks[2] { -100.0f, -100.0f };
    int peakHold[2] { 0, 0 };
    std::array<int, 4> shown {};        ///< puntini accesi sullo schermo: livelli e picchi
    bool mono = false, horizontal = false;
};

//==============================================================================
/** Casella di testo sopra area (coordinate di parent) per rinominare: Invio o clic
    fuori conferma, Esc annulla. */
void showRenameBox (juce::Component& parent, juce::Rectangle<int> area, const juce::String& current,
                    std::function<void (const juce::String&)> onDone);

} // namespace sonora
