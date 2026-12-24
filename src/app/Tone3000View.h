/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <map>
#include <set>

#include "Widgets.h"
#include "session/Tone3000.h"

/** Le parti di Guitar Studio che mostrano TONE3000. Seguono le loro regole per chi si collega
    (https://www.tone3000.com/api, Design Requirements): il marchio dove si entra, e immagine, tipo,
    formato e creatore accanto a ogni suono. */
namespace sonora
{

/** Le immagini del catalogo, che arrivano quando arrivano. */
class ToneImages
{
public:
    explicit ToneImages (tone3000::Client& c) : client (c) {}

    /** L'immagine se c'e' gia'; se no la chiede, e onLoaded avvisa quando arriva. */
    juce::Image get (const juce::String& url, bool keep = false);

    std::function<void()> onLoaded;

private:
    tone3000::Client& client;
    std::map<juce::String, juce::Image> images;
    std::set<juce::String> asked;
};

namespace tones
{
    /** L'immagine del suono che riempie il riquadro, o un disegno del suo tipo se manca. */
    void drawPicture (juce::Graphics&, juce::Rectangle<float>, float radius, const tone3000::Tone&, const juce::Image&);
    void drawAvatar (juce::Graphics&, juce::Rectangle<float>, const juce::Image&);

    /** Il marchio intero, da mostrare per primo, e quello corto per gli spazi piccoli. */
    void drawLogo (juce::Graphics&, juce::Rectangle<float>);
    void drawMark (juce::Graphics&, juce::Rectangle<float>);
    constexpr int markWidth = 41, markHeight = 14;

    /** Etichette in fila; ritorna quanto spazio hanno preso. */
    int drawChips (juce::Graphics&, juce::Rectangle<int>, const juce::StringArray&);
}

//==============================================================================
/** Prima di aprire il browser per la prima volta: cosa succede, e il permesso. */
class ToneWelcome final : public juce::Component
{
public:
    ToneWelcome();

    std::function<void()> onContinue, onClose;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    juce::Rectangle<int> card, text;
    FlatButton go { "Continua nel browser", 13.0f }, notNow { "Non ora", 13.0f };
};

/** Mentre si sceglie nel browser: sta in fondo alla colonna di sinistra. */
class ToneWaiting final : public juce::Component
{
public:
    ToneWaiting();

    static constexpr int height = 138;
    std::function<void()> onReopen, onCancel;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    FlatButton reopen { "Riapri", 12.5f }, cancel { "Annulla", 12.5f };
};

//==============================================================================
/** I suoni dell'utente e le novita' del catalogo. */
class ToneList final : public juce::Component
{
public:
    ToneList (tone3000::Client&, ToneImages&);
    ~ToneList() override;

    std::function<void()> onBrowse, onClose, onSignedOut;
    std::function<void (const tone3000::Tone&)> onChosen;

    /** Da chiamare ogni volta che compare. */
    void open();

    /** Segna il suono che si sta scaricando (0 = nessuno). */
    void setLoading (juce::int64 toneId);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    struct Grid;

    void show (tone3000::List);
    void showUserMenu();

    tone3000::Client& client;
    ToneImages& images;
    tone3000::User user;
    tone3000::List list = tone3000::List::favourites;
    int request = 0;                            ///< solo l'ultima lista chiesta conta
    juce::OwnedArray<FlatButton> tabs;
    FlatButton userButton { {}, 13.0f }, browse { {}, 13.0f }, powered { "Powered by TONE3000", 11.5f };
    IconButton close;
    juce::Viewport viewport;
    std::unique_ptr<Grid> grid;
    juce::Rectangle<int> logoArea, avatarArea;
};

//==============================================================================
/** Il suono di TONE3000 dentro al modulo scelto: di chi e', com'e' fatto, e gli altri suoi modelli. */
class TonePanel final : public juce::Component
{
public:
    TonePanel (tone3000::Client&, ToneImages&, juce::Colour);

    void setSource (const tone3000::Source&, bool enabled, const juce::String& problem);

    std::function<void (const tone3000::Tone&, const tone3000::Model&)> onModelChosen;
    std::function<void (const tone3000::Status&)> onFailed;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void showModels();

    tone3000::Client& client;
    ToneImages& images;
    tone3000::Source source;
    juce::Colour colour;
    juce::String problem;
    bool enabled = true;
    std::vector<tone3000::Model> models;
    FlatButton modelButton { {}, 12.5f }, openPage { "Apri su TONE3000", 12.5f };
    juce::Rectangle<int> picture, body;
};

} // namespace sonora
