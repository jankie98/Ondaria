/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Widgets.h"
#include "session/Manual.h"

namespace sonora
{

/** Il manuale dentro l'app: una colonna a destra, accanto al progetto, che non blocca il resto.
    Si allarga a tutta la finestra col pulsante o con un clic su una figura. */
class ManualPanel final : public juce::Component
{
public:
    static constexpr int columnWidth = 420;

    ManualPanel();
    ~ManualPanel() override;

    /** Apre un capitolo; con topic, il paragrafo o il titolo che si chiama cosi'. */
    void show (const juce::String& chapterId, const juce::String& topic = {});

    /** Riapre dove si era rimasti: la prima volta, all'indice. */
    void show();
    void dismiss();

    bool isAt (const juce::String& chapterId, const juce::String& topic = {}) const;
    bool isWide() const                         { return wide; }

    /** Aperto, chiuso, allargato o stretto. */
    std::function<void()> onLayoutChanged;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class Page;
    enum class View { contents, chapter, results };

    struct State
    {
        View view = View::contents;
        manual::Place place;
        int scroll = 0;
    };

    std::optional<manual::Place> placeOf (const juce::String& chapterId, const juce::String& topic) const;
    void go (manual::Place, bool remember = true);
    void showContents();
    void goBack();
    void search();
    void setWide (bool);
    void refresh();
    void layOut();
    bool hasSideList() const                    { return getWidth() >= 900; }

    manual::Book book;
    State state;
    std::vector<State> history;
    bool wide = false;

    juce::Viewport viewport, sideViewport;
    std::unique_ptr<Page> page, side;
    juce::TextEditor searchBox;
    IconButton backButton { "Torna indietro", icons::chevron (-1) }, wideButton { "Allarga", icons::expand() },
               closeButton { "Chiudi (Esc)", icons::close() };
    FlatButton contentsButton { "Indice", 12.5f };
};

} // namespace sonora
