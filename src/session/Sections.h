/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Le sezioni del brano: Intro, Strofa, Ritornello... Sono etichette sopra la linea del tempo,
    che non si sovrappongono mai, e servono a orientarsi e a riordinare: spostando o duplicando
    una sezione vanno con lei le sue clip e le automazioni di tutte le tracce.
    Le posizioni sono in beat. Chi chiama apre la transazione di undo, una per gesto.
*/
namespace sonora::sections
{

struct Section
{
    int id = 0;
    tracktion::BeatPosition start;
    tracktion::BeatDuration length;
    juce::String name;
    juce::Colour colour;

    tracktion::BeatPosition getEnd() const      { return start + length; }
};

/** Dalla prima all'ultima. */
std::vector<Section> getSections (tracktion::Edit&);

/** La sezione che contiene quel punto. */
std::optional<Section> getSectionAt (tracktion::Edit&, tracktion::BeatPosition);
std::optional<Section> getSection (tracktion::Edit&, int id);

/** I nomi piu' usati, ognuno con il suo colore: due strofe hanno lo stesso. */
const std::vector<std::pair<juce::String, juce::Colour>>& getCommonNames();

/** Crea una sezione, accorciata se serve per non coprire la prossima. Senza nome ne sceglie uno.
    Restituisce il suo numero, o 0 se in quel punto ce n'e' gia' una. */
int add (tracktion::Edit&, tracktion::BeatPosition start, tracktion::BeatDuration length, const juce::String& name = {});

/** Cambia il nome, e il colore se il nome e' fra quelli comuni. */
void rename (tracktion::Edit&, int id, const juce::String& name);
void setColour (tracktion::Edit&, int id, juce::Colour);

/** Cambia i bordi dell'etichetta, senza toccare le clip e senza coprire le vicine. */
void setRange (tracktion::Edit&, int id, tracktion::BeatPosition start, tracktion::BeatPosition end, tracktion::BeatDuration minLength);

/** Toglie l'etichetta. Le clip restano. */
void remove (tracktion::Edit&, int id);

/** Dove finirebbe una sezione trascinata fin li': il bordo di sezione, o la battuta, piu' vicino. */
tracktion::BeatPosition getDropPosition (tracktion::Edit&, int id, tracktion::BeatPosition);

/** Sposta la sezione con tutto quello che contiene: finisce subito prima di quello che ora sta in
    position, e il resto scala per farle posto. Le clip a cavallo dei bordi si dividono. Fallisce,
    senza cambiare niente, se una traccia con delle clip e' congelata. */
juce::Result moveWithContent (tracktion::Edit&, int id, tracktion::BeatPosition position);

/** Ripete la sezione subito dopo se stessa, con clip e automazioni. Quello che viene dopo scala. */
juce::Result duplicateWithContent (tracktion::Edit&, int id);

} // namespace sonora::sections
