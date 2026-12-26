/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "Recording.h"
#include "Tone3000.h"
#include "devices/GuitarDevices.h"
#include "devices/NamDevice.h"

/** Guitar Studio senza interfaccia: la traccia della chitarra, i suoi moduli e i suoni.

    La chitarra e' una traccia come le altre, con una proprieta' che la distingue: session,
    arrangement, mixer ed export la vedono senza sapere niente di Guitar Studio. I moduli
    sono i device della sua catena, prima del fader. In testa c'e' un accordatore, che non
    tocca il suono e non fa parte dei moduli.

    Il punto di presa della DI e' subito dopo il trim d'ingresso (il guadagno d'ingresso del
    motore) e prima di ogni device: quello che si registra sulla traccia e' sempre la DI, e
    riascoltandola passa dalla stessa catena.
*/
namespace sonora::guitar
{

/** La traccia della chitarra, o nullptr se il progetto non ce l'ha ancora. */
tracktion::AudioTrack* findTrack (tracktion::Edit&);

/** La traccia della chitarra; se manca la crea in fondo, con il primo ingresso audio, tutti
    i moduli e il primo suono di partenza. Entra nella voce di annulla corrente. */
tracktion::AudioTrack* ensureTrack (tracktion::Edit&);

/** I moduli nell'ordine in cui il suono li attraversa. */
tracktion::Plugin::Array getModules (tracktion::AudioTrack&);

/** L'accordatore in testa alla catena (nullptr se e' stato tolto). */
devices::TunerDevice* getTuner (tracktion::AudioTrack&);

/** Sposta un modulo: position e' il posto che avra' nella lista di getModules. */
void moveModule (tracktion::AudioTrack&, tracktion::Plugin&, int position);

/** Aggiunge un modulo del tipo dato (xmlTypeName). Va dopo l'ampli e il cabinet se e' un
    effetto d'ambiente, prima se e' un pedale. nullptr se il tipo non esiste. */
tracktion::Plugin::Ptr addModule (tracktion::AudioTrack&, const juce::String& type);

/** Usa un modello NAM (file .nam) nella voce di annulla corrente. Un ampli prende il posto di
    quello in uso, che resta nella catena ma spento; un pedale va prima dell'ampli. Se il file
    dice che la cassa c'e' gia' il cabinet si spegne, se dice che manca si accende. module e'
    il modulo che lo suona. Se il file non va bene non cambia niente. */
juce::Result useNamModel (tracktion::AudioTrack&, const juce::File&, tracktion::Plugin::Ptr* module = nullptr);

/** Mette una cassa (IR) nel cabinet della catena, che si accende; se non c'e' lo aggiunge. Nella
    voce di annulla corrente; se il file non va bene non cambia niente. */
juce::Result useCabinetFile (tracktion::AudioTrack&, const juce::File&, tracktion::Plugin::Ptr* module = nullptr);

/** Cambia il file di un modulo NAM o di un cabinet, senza toccare il resto della catena. */
juce::Result replaceFile (tracktion::Plugin&, const juce::File&);

/** Il suono di TONE3000 che un modulo sta usando, non valido se viene da altrove. Thread dei messaggi. */
const tone3000::Source& getSource (const tracktion::Plugin&);

/** Torna all'ampli di Ondaria con la voce data, spegnendo quelli NAM. */
void useBuiltInAmp (tracktion::AudioTrack&, int voice);

/** L'ampli che si sente: quello acceso, di Ondaria o NAM. Se sono tutti spenti il primo che
    c'e', nullptr se non ce ne sono. */
tracktion::Plugin* getAmp (tracktion::AudioTrack&);

/** Vero per gli ampli: quelli di Ondaria e i modelli NAM che non sono pedali. */
bool isAmp (const tracktion::Plugin&);

/** Nome corto di un modulo e valore che lo riassume ("Crunch", "375 ms"). */
juce::String getModuleName (tracktion::Plugin&);
juce::String getModuleSummary (tracktion::Plugin&);

/** Il parametro che conta di piu' di un modulo, per la manopola piccola (puo' mancare). */
tracktion::AutomatableParameter::Ptr getMainParameter (tracktion::Plugin&);

//==============================================================================
/** L'ingresso audio scelto per la traccia, se e' collegato. */
tracktion::WaveInputDevice* getInputDevice (tracktion::AudioTrack&);

/** Cosa resta registrato. La DI e' la chitarra pulita: riascoltandola passa dalla catena, e il
    suono si puo' cambiare anche dopo. Il suono finito e' l'uscita della catena, su una
    traccia sua. */
enum class RecordMode { di, both, sound };

RecordMode getRecordMode (tracktion::AudioTrack&);

/** Cambia cosa si registra, dalla prossima presa. */
void setRecordMode (recording::Recorder&, tracktion::AudioTrack&, RecordMode);

/** La traccia del suono finito, o nullptr se non e' mai servita. */
tracktion::AudioTrack* findSoundTrack (tracktion::AudioTrack& guitar);

/** La traccia del suono finito; se manca la crea sotto la chitarra, nella voce di annulla corrente. */
tracktion::AudioTrack* ensureSoundTrack (tracktion::AudioTrack& guitar);

/** Ascolto dal vivo attraverso la catena. */
bool isListening (const tracktion::AudioTrack&);

/** Vero se la chitarra arriva davvero alla catena: ingresso presente e aperto, collegato alla traccia, e
    il motore lo sta facendo passare. isListening dice solo che lo si e' chiesto. */
bool isHeard (tracktion::AudioTrack&);
void setListening (recording::Recorder&, tracktion::AudioTrack&, bool);

/** Avvia una presa nel modo scelto, o ferma quella in corso. Con l'ascolto spento si puo'
    registrare solo la DI: il suono finito esiste solo se la chitarra passa dalla catena.
    onDone dice com'e' andata, anche piu' tardi. */
void toggleRecording (recording::Recorder&, tracktion::AudioTrack&, std::function<void (juce::Result)> onDone);

//==============================================================================
/** Un suono: tutta la catena, con ordine, moduli accesi e valori. */
struct Sound
{
    juce::String name;
    juce::String character;     ///< "Crunch", "Pulito", "NAM", "Senza ampli"
    juce::File file;            ///< vuoto per i suoni di partenza
    std::shared_ptr<const juce::XmlElement> content;

    bool isFactory() const      { return file == juce::File(); }
};

/** I suoni di partenza, scritti nel codice. */
const std::vector<Sound>& getFactorySounds();

/** I suoni salvati, in ordine alfabetico. I file che non si leggono restano fuori. */
std::vector<Sound> getUserSounds (tracktion::Engine&);

juce::File getSoundsFolder (tracktion::Engine&);

/** Il file che avrebbe un suono con questo nome; non valido se il nome non va bene. */
juce::File getSoundFile (tracktion::Engine&, const juce::String& name);

/** Applica un suono nella voce di annulla corrente. Se i moduli sono gia' gli stessi cambia
    solo i valori, e il suono non si interrompe. Se qualcosa manca (un plugin non installato)
    lo dice nel risultato, dopo aver applicato il resto; se il suono non si legge non cambia
    niente. */
juce::Result applySound (tracktion::AudioTrack&, const Sound&);

/** La catena com'e' adesso, con questo nome. Non tocca niente. */
juce::Result captureSound (tracktion::AudioTrack&, const juce::String& name, Sound&);

/** Salva la catena com'e' adesso, e la traccia passa a quel suono. */
juce::Result saveSound (tracktion::AudioTrack&, const juce::String& name);

/** Nome dell'ultimo suono applicato o salvato, e se da allora la catena e' cambiata. */
juce::String getSoundName (tracktion::AudioTrack&);
bool isSoundModified (tracktion::AudioTrack&);

//==============================================================================
/** Le varianti: quattro catene complete dentro al progetto (A, B, C, D), per passare dalla
    strofa al ritornello con un clic. Quella in uso e' la catena stessa: le modifiche restano
    a lei, e si mettono da parte quando si passa a un'altra. */
constexpr int numVariants = 4;

int getVariant (tracktion::AudioTrack&);

/** Vero se la variante e' in uso o ha gia' una catena sua. */
bool hasVariant (tracktion::AudioTrack&, int index);

/** Il preset da cui viene la variante (vuoto se non c'e'). */
juce::String getVariantSound (tracktion::AudioTrack&, int index);

/** Passa a un'altra variante, nella voce di annulla corrente. Una variante ancora vuota parte
    dalla catena di adesso. Come applySound, dice se manca qualcosa. */
juce::Result useVariant (tracktion::AudioTrack&, int index);

/** Svuota una variante che non e' in uso. */
void clearVariant (tracktion::AudioTrack&, int index);

} // namespace sonora::guitar
