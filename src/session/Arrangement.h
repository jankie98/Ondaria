/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Logica dell'arrangement: clip sulla linea del tempo delle tracce.

    Le posizioni sono in beat dall'inizio del progetto. Chi chiama apre la
    transazione di undo (una per gesto), come per il piano roll.
*/
namespace sonora::arrangement
{

/** Clip della linea del tempo di una traccia (esclusi gli slot della session). */
juce::Array<tracktion::Clip*> getClips (tracktion::AudioTrack&);

/** Battute in beat secondo il metro all'inizio del progetto. */
tracktion::BeatDuration barLength (tracktion::Edit&);

/** Griglia adattiva: il passo piu' fine (in beat, potenze di due della battuta) che
    resta largo almeno minPixels allo zoom dato. Piu' ingrandisci, piu' la griglia
    si infittisce; quando allontani, passa a battute intere e poi a gruppi di battute. */
double adaptiveGridBeats (double pixelsPerBeat, double beatsPerBar, double minPixels = 14.0);

/** Nome del passo di griglia ("1/16", "1 battuta", "4 battute"...). */
juce::String gridName (double beats, double beatsPerBar);

/** Crea una clip MIDI vuota a partire da start. */
tracktion::MidiClip* createMidiClip (tracktion::AudioTrack&, tracktion::BeatPosition start, int lengthInBars = 1);

/** Crea una clip da un file audio o MIDI a partire da start. */
tracktion::Clip* createClipFromFile (tracktion::AudioTrack&, tracktion::BeatPosition start, const juce::File&);

/** Sposta una clip (anche su un'altra traccia). L'inizio non va sotto zero. */
void moveClip (tracktion::Clip&, tracktion::BeatPosition newStart, tracktion::AudioTrack* newTrack = nullptr);

/** Cambia la lunghezza di una clip (minimo minLength). */
void resizeClip (tracktion::Clip&, tracktion::BeatDuration newLength, tracktion::BeatDuration minLength);

/** Duplica una clip subito dopo se stessa. */
tracktion::Clip* duplicateClip (tracktion::Clip&);

void deleteClip (tracktion::Clip&);

//==============================================================================
/** Sposta l'inizio della clip lasciando fermo il contenuto: accorcia o riscopre quello che
    c'era prima. Una clip audio non va oltre l'inizio del file; una clip MIDI si puo'
    allungare anche a sinistra, con spazio vuoto. */
void trimClipStart (tracktion::Clip&, tracktion::BeatPosition newStart, tracktion::BeatDuration minLength);

/** Taglia in due le clip che contengono quel punto. Restituisce le meta' di destra. */
juce::Array<tracktion::Clip*> splitClips (const juce::Array<tracktion::Clip*>&, tracktion::BeatPosition);

/** Duplica un gruppo di clip subito dopo l'ultima, con le stesse distanze. */
juce::Array<tracktion::Clip*> duplicateClips (const juce::Array<tracktion::Clip*>&);

/** Copia una clip nello stesso punto (per Ctrl+trascina). */
tracktion::Clip* copyInPlace (tracktion::Clip&);

/** Unisce le clip, traccia per traccia: il MIDI in una clip sola, l'audio in un file nuovo
    nella cartella "Unite" accanto al progetto (i file di partenza restano). Con l'audio il
    trasporto si ferma. joined riceve le clip nuove. */
juce::Result joinClips (const juce::Array<tracktion::Clip*>&, juce::Array<tracktion::Clip*>& joined);

/** Silenzia le clip se almeno una suona, altrimenti le riattiva. Restituisce true se ora sono mute. */
bool toggleMute (const juce::Array<tracktion::Clip*>&);

/** Dissolvenza all'inizio o alla fine; le due insieme non superano la lunghezza della clip. */
enum class FadeEdge { start, end };
void setFade (tracktion::AudioClipBase&, FadeEdge, tracktion::TimeDuration);

/** Le clip copiate. Regge anche il passaggio a un altro progetto: ricorda i file audio per
    percorso assoluto e le lunghezze in beat. */
class Clipboard
{
public:
    void copy (const juce::Array<tracktion::Clip*>&);
    bool isEmpty() const                { return items.empty(); }
    int size() const                    { return (int) items.size(); }

    struct Pasted
    {
        juce::Array<tracktion::Clip*> clips;
        int skipped = 0;                ///< finivano su una traccia congelata o che non c'e'
        tracktion::BeatPosition end;    ///< dove finisce quello che si e' incollato
    };

    /** Incolla a partire da quel punto. La clip piu' in alto va su firstTrack; se il gruppo
        uscirebbe in basso, sale quanto basta. */
    Pasted paste (tracktion::AudioTrack& firstTrack, tracktion::BeatPosition) const;

private:
    struct Item
    {
        juce::ValueTree state;
        juce::File source;
        int track = 0;                  ///< dalla traccia piu' in alto del gruppo
        tracktion::BeatDuration start, length, offset;
        bool followsTempo = false;      ///< MIDI o audio con il warp: la lunghezza e' in beat
    };

    std::vector<Item> items;
    int numTracks = 0;
};

//==============================================================================

/** True se almeno una traccia sta suonando le clip della session invece dell'arrangement. */
bool isAnyTrackPlayingSession (tracktion::Edit&);

/** "Torna all'arrangement": ferma le clip della session e fa suonare la linea del tempo. */
void backToArrangement (tracktion::Edit&);

/** Fine dell'ultima clip, in beat (almeno minBars battute). */
tracktion::BeatPosition getEndOfContent (tracktion::Edit&, int minBars = 16);

} // namespace sonora::arrangement
