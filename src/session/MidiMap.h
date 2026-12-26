/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Manopole, fader, pulsanti e pedali di un controller MIDI che muovono i comandi di Ondaria.

    Un'associazione lega un comando fisico (Source) a un bersaglio, scritto come testo stabile:
    "param/<device>/<parametro>", "mute/<traccia>", "scene/3", "cmd/play"... Quelle dei comandi
    generali ("cmd/") valgono in tutti i progetti e stanno nelle impostazioni; le altre parlano di
    tracce e device, quindi stanno nel progetto e si annullano come il resto.

    I moduli della chitarra sono un caso a parte: un preset puo' rifare tutta la catena, e una
    pedaliera deve continuare a muovere il Gain di quella nuova. Si riconoscono dal tipo
    ("guitar/ampli/0/gain") e, come i comandi generali, valgono in tutti i progetti.

    I messaggi arrivano dal thread del MIDI: li' si guarda solo se il comando e' associato e si
    mette in coda. Tutto il resto succede sul thread dei messaggi.
*/
namespace sonora::midimap
{

/** Un comando fisico di un controller. */
struct Source
{
    enum class Kind { controller, note, program, pitchBend };

    juce::String device;
    int channel = 1;
    Kind kind = Kind::controller;
    int number = 0;

    bool operator== (const Source& o) const
    {
        return channel == o.channel && kind == o.kind && number == o.number && device == o.device;
    }

    juce::String getName() const;           ///< "CC 21", "Nota C3", "Programma 5"

    /** Il comando che ha mandato il messaggio, se ne ha uno: orologio, sysex e simili no. */
    static std::optional<Source> from (const juce::String& device, const juce::MidiMessage&);
};

/** Che cosa si puo' fare con un bersaglio. */
enum class Kind
{
    trigger,        ///< succede e basta: lancia una clip
    onOff,          ///< acceso o spento: muto, bypass
    value           ///< da 0 a 1: volume, manopola di un device
};

/** Come si legge il comando fisico. */
enum class Mode
{
    absolute,       ///< manopola, fader o pedale: la posizione e' il valore
    toggle,         ///< pulsante: ogni pressione cambia stato
    hold,           ///< pulsante: acceso finche' manda un valore alto
    encoder127,     ///< manopola senza fine: 1 avanti, 127 indietro
    encoder63,      ///< 65 avanti, 63 indietro
    encoder65       ///< 1 avanti, 65 indietro
};

enum class Curve { linear, gentle, quick };

struct Binding
{
    int id = 0;                             ///< negativo se vale in tutti i progetti
    Source source;
    juce::String target;
    juce::String name;                      ///< del bersaglio quando si e' associato: serve se poi non si trova
    Mode mode = Mode::absolute;
    Curve curve = Curve::linear;
    float minimum = 0.0f, maximum = 1.0f;   ///< dove finiscono i due estremi; al contrario inverte il verso
    bool takeover = true;                   ///< il valore non salta: aspetta che la manopola lo raggiunga

    bool isGlobal() const       { return id < 0; }
};

/** Un bersaglio trovato nel progetto aperto. */
struct Target
{
    Kind kind = Kind::trigger;
    juce::String name;

    std::function<void()> fire;                             ///< trigger
    std::function<void()> release;                          ///< trigger: il comando fisico si e' alzato, se lo dice
    std::function<bool()> isOn;                             ///< onOff
    std::function<void (bool)> setOn;

    tracktion::AutomatableParameter::Ptr param;             ///< value: un parametro...
    std::function<tracktion::AutomatableParameter::Ptr()> create;   ///< ...che nasce al primo movimento
    std::function<float()> get;                             ///< ...o un valore qualunque, da 0 a 1
    std::function<void (float)> set;
    std::function<juce::String()> text;
    int numStates = 0;                                      ///< per i valori a scatti

    /** Perche' adesso non si puo' muovere (vuoto se si puo'). */
    std::function<juce::String()> blocked;

    float getValue() const;
    juce::String getText() const;
};

/** Gli identificativi dei bersagli. */
namespace targets
{
    juce::String command (const juce::String& name);
    juce::String parameter (tracktion::AutomatableParameter&);
    juce::String send (tracktion::AudioTrack&, int bus);
    juce::String mute (tracktion::AudioTrack&);
    juce::String solo (tracktion::AudioTrack&);
    juce::String arm (tracktion::AudioTrack&);
    juce::String stop (tracktion::AudioTrack&);
    juce::String power (tracktion::Plugin&);
    juce::String slot (tracktion::AudioTrack&, int scene);
    juce::String scene (int index);

    bool isGlobal (const juce::String& target);
}

/** I modi che hanno senso per un bersaglio, il primo e' quello di partenza. */
std::vector<Mode> getModes (Kind, Source::Kind);
juce::String getModeName (Mode);
juce::String getCurveName (Curve);
float applyCurve (Curve, float);

/** Quanti scatti ha fatto una manopola senza fine: positivi in avanti. */
int getEncoderSteps (Mode, int value);

//==============================================================================
class Router final : private juce::AsyncUpdater,
                     private juce::Timer,
                     private juce::ValueTree::Listener
{
public:
    explicit Router (tracktion::Engine&);
    ~Router() override;

    /** Il progetto aperto; nullptr prima di chiuderlo. */
    void setEdit (tracktion::Edit*);

    //==============================================================================
    /** Un comando generale dell'app: diventa il bersaglio "cmd/<name>". Se muove un parametro del
        progetto aperto lo dice con create, che si chiede di nuovo a ogni giro. */
    void addCommand (const juce::String& name, Target);

    struct CommandInfo { juce::String target, name; };
    std::vector<CommandInfo> getCommands() const;

    /** Azioni che dipendono da chi registra; senza, armare non fa niente e uno slot lancia la sua clip. */
    std::function<void (tracktion::AudioTrack&, bool)> onArm;
    std::function<bool (tracktion::AudioTrack&)> isArmed;
    std::function<void (tracktion::AudioTrack&, int scene)> onSlot;

    std::optional<Target> find (const juce::String& target) const;

    //==============================================================================
    /** Prima quelle del progetto, poi quelle di tutti i progetti. */
    std::vector<Binding> getBindings() const;
    std::vector<Binding> getBindingsFor (const juce::String& target) const;

    /** Collega; se il bersaglio aveva gia' un comando fisico lo sostituisce. Un comando fisico puo'
        muovere piu' bersagli. Restituisce l'id. */
    int bind (const Source&, const juce::String& target);
    void update (const Binding&);               ///< ritocchi ravvicinati si annullano insieme
    void remove (int id);

    //==============================================================================
    /** Il prossimo comando fisico mosso si associa al bersaglio. */
    void learn (const juce::String& target);
    void stopLearning();
    juce::String getLearningTarget() const      { return learning; }

    std::function<void (const Binding&)> onLearnt;
    std::function<void()> onChanged;                                    ///< associazioni cambiate, anche da annulla
    std::function<void (const juce::String&)> onMessage;                ///< per la barra di stato

    /** L'ultimo comando fisico mosso, associato o no. */
    struct Activity
    {
        Source source;
        int value = 0;
        juce::uint32 count = 0;
    };

    std::optional<Activity> getLastActivity() const;

    //==============================================================================
    /** Un messaggio di un controller, da qualunque thread. True se e' servito qui: non deve suonare. */
    bool handleMessage (const juce::String& device, const juce::MidiMessage&);

    /** Subito, invece di aspettare il giro dei messaggi (per i test). */
    void flush();

private:
    struct Event
    {
        Source source;
        int value = 0;                  ///< come arriva: 0-127, o 0-16383 per il pitch bend
        bool learning = false;
    };

    struct Active;

    void handleAsyncUpdate() override;
    void timerCallback() override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;

    juce::ValueTree listFor (bool global, bool create) const;
    juce::UndoManager* undoFor (bool global) const;
    void changed();
    void rebuild();
    void saveGlobal();
    void learnFrom (const Event&);
    void finishLearning (const Source&);
    void apply (Active&, const Event&);
    void applyValue (Active&, const Event&, bool pressed);
    void moveTo (Active&, float);
    void endGesture (Active&);

    tracktion::Engine& engine;
    tracktion::Edit* edit = nullptr;
    juce::ValueTree projectState;               ///< quello dell'edit, per ascoltarlo
    juce::ValueTree global;
    std::vector<std::pair<juce::String, Target>> commands;
    std::vector<std::unique_ptr<Active>> active;
    bool stale = false;

    int lastUpdated = 0;
    juce::uint32 lastUpdateTime = 0;

    juce::String learning;
    std::optional<Event> firstHeard;            ///< il primo messaggio mentre si impara
    juce::uint32 firstHeardTime = 0;

    // Condivisi col thread del MIDI
    mutable juce::CriticalSection lock;
    std::vector<Source> mapped;
    std::vector<Source> held;                   ///< note prese qui: anche il loro rilascio e' nostro
    std::vector<Event> queue;
    std::optional<Activity> last;
    bool learningNow = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Router)
};

/** Per il comportamento del motore: passa il messaggio al Router vivo, se c'e'. */
bool intercept (const juce::String& device, const juce::MidiMessage&);

} // namespace sonora::midimap
