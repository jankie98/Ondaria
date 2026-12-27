/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Session.h"

/**
    Gruppi di tracce: le tracce dentro si sommano, passano dai device del gruppo e poi dal
    suo fader. Un gruppo ha anche muto, solo e mandate suoi.

    Sotto c'e' una FolderTrack submix di Tracktion. Un gruppo non ne contiene altri, e i
    ritorni restano fuori: ricevono le mandate di tutti.

    Le funzioni che modificano il progetto vanno chiamate dentro una transazione dell'undo.
*/
namespace sonora::groups
{
    /** Tutti i gruppi, nell'ordine del progetto. */
    std::vector<tracktion::FolderTrack*> getGroups (tracktion::Edit&);

    /** Il gruppo che contiene la traccia, nullptr se e' fuori dai gruppi. */
    tracktion::FolderTrack* getGroupOf (const tracktion::Track&);

    /** Le tracce del gruppo, in ordine. */
    std::vector<tracktion::AudioTrack*> getTracks (const tracktion::FolderTrack&);

    /** Tracce e gruppi come si mostrano: ogni gruppo prima delle sue tracce, che mancano
        quando e' chiuso. */
    std::vector<tracktion::Track*> getVisibleTracks (tracktion::Edit&);

    /** Aperto si vedono le sue tracce. E' solo vista: si salva, ma non entra nell'annulla. */
    bool isOpen (const tracktion::FolderTrack&);
    void setOpen (tracktion::FolderTrack&, bool);

    /** Queste tracce si possono mettere in un gruppo nuovo? Se no, why riceve il motivo. */
    bool canGroup (const std::vector<tracktion::AudioTrack*>&, juce::String* why = nullptr);

    /** Un gruppo nuovo con queste tracce, al posto della prima. nullptr se non si puo'. */
    tracktion::FolderTrack* group (const std::vector<tracktion::AudioTrack*>&, const juce::String& name = {});

    /** Le tracce tornano fuori, nello stesso posto. I device del gruppo si perdono. */
    void ungroup (tracktion::FolderTrack&);

    /** Mette la traccia in fondo al gruppo, togliendola da quello in cui era. */
    bool addTrack (tracktion::FolderTrack&, tracktion::AudioTrack&);

    /** Porta la traccia fuori, subito dopo il gruppo. Un gruppo rimasto vuoto si elimina. */
    void removeTrack (tracktion::AudioTrack&);

    /** Elimina il gruppo con tutte le sue tracce. */
    void deleteGroup (tracktion::FolderTrack&);

    //==============================================================================
    /** Lancia insieme le clip delle tracce del gruppo in una scena. */
    void launchScene (tracktion::FolderTrack&, int sceneIndex);
    void stop (tracktion::FolderTrack&);
    session::SceneState getSceneState (const tracktion::FolderTrack&, int sceneIndex);

    //==============================================================================
    /** Finche' vive, il gruppo della traccia non e' muto: serve quando si calcola il suono
        della traccia da sola. */
    class ScopedUnmute
    {
    public:
        explicit ScopedUnmute (const tracktion::Track&);
        ~ScopedUnmute();

    private:
        tracktion::FolderTrack::Ptr group;

        JUCE_DECLARE_NON_COPYABLE (ScopedUnmute)
    };
}
