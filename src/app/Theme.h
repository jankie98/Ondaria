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
    inline juce::Colour background   { 0xff1d1e22 };
    inline juce::Colour sidebar      { 0xff1d1e23 };
    inline juce::Colour panel        { 0xff282a2f };
    inline juce::Colour panelLight   { 0xff33353b };
    inline juce::Colour hover        { 0xff3c3f46 };
    inline juce::Colour divider      { 0xff2b2d32 };
    inline juce::Colour outline      { 0xff4a4d56 };
    inline juce::Colour emptySlot    { 0xff222328 };
    inline juce::Colour text         { 0xfff2f2f4 };
    inline juce::Colour textMid      { 0xffb9bcc4 };
    inline juce::Colour textDim      { 0xffa2a5ae };
    inline juce::Colour accent       { 0xffff9352 };
    inline juce::Colour play         { 0xff4fd890 };
    inline juce::Colour record       { 0xffff6767 };
    inline juce::Colour warning      { 0xfff5c451 };
    inline juce::Colour selection    { 0xff3f424a };

    // Le superfici, che disegna surface::
    inline juce::Colour raised       { 0xff35373e };
    inline juce::Colour card         { 0xff282a30 };
    inline juce::Colour knob         { 0xff52555f };
    inline juce::Colour slot         { 0xff0e0f11 };        ///< guida dei fader
    inline juce::Colour ledOff       { 0xff585b65 };        ///< spia spenta, puntini spenti dei livelli

    // I display sono vetro scuro: nero nel tema scuro, grigio in quello chiaro. Per i colori li' sopra usa theme::lit
    inline juce::Colour display      { 0xff0f1012 };
    inline juce::Colour displayText  { 0xffeeeff3 };
    inline juce::Colour displayDim   { 0xffa3a6af };
    inline juce::Colour dotOff       { 0xff25272c };        ///< puntini spenti di un display
    inline juce::Colour displayGrid  { 0xff2c2e34 };        ///< righe di un grafico
    inline juce::Colour displayWarm  { 0xffff8a3c };        ///< le cifre e le scritte a puntini, arancioni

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

    /** Nella finestra principale i menu stanno dentro l'app: cosi' hanno angoli tondi e ombra su ogni sistema. */
    juce::Component* getParentComponentForMenuOptions (const juce::PopupMenu::Options&) override;
    void preparePopupMenuWindow (juce::Component&) override;
    void drawPopupMenuBackgroundWithOptions (juce::Graphics&, int width, int height, const juce::PopupMenu::Options&) override;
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
