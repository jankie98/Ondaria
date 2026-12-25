/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_utils/juce_audio_utils.h>

namespace sonora
{

/** Palette attiva: superfici neutre, il colore lo portano clip e stato.
    I valori cambiano con theme::apply (scuro o chiaro): leggili al momento di
    disegnare, non copiarli in membri. */
namespace colours
{
    inline juce::Colour background   { 0xff1c1d20 };
    inline juce::Colour sidebar      { 0xff212226 };
    inline juce::Colour panel        { 0xff2b2c31 };
    inline juce::Colour panelLight   { 0xff36383e };
    inline juce::Colour hover        { 0xff3f4148 };
    inline juce::Colour divider      { 0xff303237 };
    inline juce::Colour outline      { 0xff4b4e57 };
    inline juce::Colour emptySlot    { 0xff141518 };
    inline juce::Colour text         { 0xffececee };
    inline juce::Colour textMid      { 0xffc8cad0 };
    inline juce::Colour textDim      { 0xffaeb1b9 };
    inline juce::Colour accent       { 0xff86a6ff };
    inline juce::Colour play         { 0xff52dc8b };
    inline juce::Colour record       { 0xffff7d80 };
    inline juce::Colour warning      { 0xfff5b34a };
    inline juce::Colour selection    { 0xff3c3f48 };

    // Rilievo: ogni superficie sfuma da un tono all'altro. Le disegna surface::
    inline juce::Colour raisedTop    { 0xff3e4046 };
    inline juce::Colour raisedBottom { 0xff313338 };
    inline juce::Colour panelTop     { 0xff303136 };
    inline juce::Colour panelBottom  { 0xff292a2e };
    inline juce::Colour knobTop      { 0xff4b4d55 };
    inline juce::Colour knobBottom   { 0xff303137 };
    inline juce::Colour slot         { 0xff0c0d0f };        ///< guida dei fader
    inline juce::Colour ledOff       { 0xff5c5f69 };        ///< spia spenta, puntini spenti dei livelli
    inline juce::Colour edge         { 0x14ffffff };        ///< filo di luce sul bordo alto
    inline juce::Colour shadow       { 0x70000000 };

    // I display sono vetro scuro: nero nel tema scuro, grigio in quello chiaro. Per i colori li' sopra usa theme::lit
    inline juce::Colour display      { 0xff101114 };
    inline juce::Colour displayText  { 0xffeeeff2 };
    inline juce::Colour displayDim   { 0xffaeb1b9 };
    inline juce::Colour dotOff       { 0xff26282d };        ///< puntini spenti di un display
    inline juce::Colour displayGrid  { 0xff34363d };        ///< righe di un grafico
    inline juce::Colour displayWarm  { 0xffffbf6b };        ///< le cifre e le scritte a puntini, arancioni

    /** Testo e icone sopra il colore pieno di una traccia o di una clip: scuro in tutti i temi.
        Sopra i colori della palette, che nel tema chiaro sono piu' scuri, usa theme::textOn. */
    inline juce::Colour ink          { 0xff121316 };
}

/** Temi dell'interfaccia. */
namespace theme
{
    enum class Kind { dark, light };

    Kind current();
    juce::String name (Kind);

    /** Cambia la palette, aggiorna il LookAndFeel e ridisegna tutte le finestre.
        I componenti con colori impostati a mano li riprendono in lookAndFeelChanged. */
    void apply (Kind);

    /** Un colore preso dalla palette (anche di un altro tema) diventa il suo
        corrispondente nella palette attiva, alpha compresa; gli altri restano uguali.
        Per i colori salvati nei membri dei widget. */
    juce::Colour follow (juce::Colour);

    /** Un colore di traccia per segni piccoli (tacche, contorni, icone): resta com'e' se si
        distingue dai pannelli, altrimenti si scurisce. */
    juce::Colour readable (juce::Colour);

    /** Un colore (della palette o di una traccia) da usare sopra un display. */
    juce::Colour lit (juce::Colour);

    /** Un colore della palette per riempire: piatto e chiaro in tutti i temi, con sopra textOn.
        Quelli del tema chiaro sono scuri perche' servono a scrivere. */
    juce::Colour fill (juce::Colour);

    /** Vero per i grigi dei pannelli e dei pulsanti: chi li disegna usa surface::raised. */
    bool isNeutral (juce::Colour);

    /** Testo o icona sopra un colore pieno: scuro o bianco, quello che si legge meglio. */
    juce::Colour textOn (juce::Colour fill);

    /** Un colore di traccia per linee sottili, forme d'onda e note: piu' chiaro sul tema
        scuro (di quanto dice amount), piu' scuro su quello chiaro, dove sbiadirebbe. */
    juce::Colour line (juce::Colour, float amount = 0.3f);

    /** Tema salvato nelle impostazioni (scuro se mai scelto). */
    Kind load (juce::PropertySet&);
    void save (juce::PropertySet&, Kind);
}

/** Modalita' performance: per suonare dal vivo. Solo la session, slot piu' grandi
    da centrare al volo, niente animazioni continue che non servono. */
namespace performance
{
    inline bool enabled = false;

    inline int slotHeight()     { return enabled ? 44 : 34; }
    inline int minColumnWidth() { return enabled ? 168 : 144; }
    inline int maxColumnWidth() { return enabled ? 240 : 204; }
}

/** Misure ricorrenti, su una griglia da 4 px. */
namespace metrics
{
    inline constexpr int topBarHeight   = 60;
    inline constexpr int browserWidth   = 248;
    inline constexpr int detailHeight   = 244;
    inline constexpr int gap            = 4;
    inline constexpr float radius       = 6.0f;
}

/** Caratteri dell'interfaccia: Inter per il testo, JetBrains Mono per numeri e tempi.
    Sotto gli 11 px (10.5 per i numeri) non si scende: sugli schermi normali non si legge. */
namespace fonts
{
    enum class Weight { regular, medium, semibold };

    juce::Font ui (float height, Weight = Weight::regular);
    juce::Font mono (float height);
}

/** Proprieta' di uno Slider rotante: l'arco parte dal centro invece che dall'inizio. */
inline const juce::Identifier bipolarKnob { "bipolarKnob" };

/** Valore iniziale (0..1) segnato sulla corona di una manopola. */
inline const juce::Identifier knobDefault { "knobDefault" };

/** Proprieta' di uno slider lineare: la parte percorsa si riempie del suo colore. */
inline const juce::Identifier filledFader { "filledFader" };

class SonoraLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SonoraLookAndFeel();

    /** Ricarica i colori dei widget dalla palette attiva. */
    void refreshColours();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& background,
                               bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    void drawTableHeaderBackground (juce::Graphics&, juce::TableHeaderComponent&) override;
    void drawTableHeaderColumn (juce::Graphics&, juce::TableHeaderComponent&, const juce::String& name, int columnId,
                                int width, int height, bool isMouseOver, bool isMouseDown, int columnFlags) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;

    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;

    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height,
                        bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                        bool isMouseOver, bool isMouseDown) override;
    int getDefaultScrollbarWidth() override     { return 8; }

    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    juce::Font getPopupMenuFont() override;
    int getPopupMenuBorderSize() override                       { return 5; }
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardHeight, int& width, int& height) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                            bool hasSubMenu, const juce::String& text, const juce::String& shortcut, const juce::Drawable* icon, const juce::Colour* textColour) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPosProportional,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;

    juce::Font getLabelFont (juce::Label&) override;

private:
    static juce::Point<float> getCapSize (juce::Slider&);
};

} // namespace sonora
