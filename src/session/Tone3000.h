/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Il catalogo di TONE3000 (https://www.tone3000.com/api): ampli, pedali e casse catturati dalla
    sua comunita'. Si sfoglia e si sceglie sul loro sito, nel browser; qui arriva il suono scelto.

    I suoni sono di chi li ha fatti: nome, creatore e licenza viaggiano sempre insieme al file, e si
    scarica solo quello che l'utente ha scelto.
*/
namespace sonora::tone3000
{

struct User
{
    juce::String name, avatarUrl;
};

/** Un modello dentro un suono: lo stesso ampli con altre regolazioni. */
struct Model
{
    juce::int64 id = 0;
    juce::String name, url;
    juce::String architecture;              ///< "1", "2", "custom"; vuoto per le casse
};

/** Un suono del catalogo. */
struct Tone
{
    juce::int64 id = 0;
    juce::String title, description, gear, format, license, imageUrl, pageUrl;
    User creator;
    int olderModels = 0, customModels = 0;  ///< quanti ne ha oltre a quelli A2

    bool isCabinet() const                  { return format == "ir"; }

    /** Vero se Ondaria lo sa suonare: il catalogo ha anche formati di altri programmi. */
    bool isPlayable() const                 { return format == "nam" || format == "ir"; }

    juce::String getGearName() const;       ///< "Ampli e cassa"
    juce::String getFormatName() const;     ///< "NAM", "IR"
    juce::String getLicenseName() const;    ///< "CC BY-NC"

    static Tone fromVar (const juce::var&);
    juce::var toVar() const;                ///< solo quello che serve, con i nomi del catalogo
};

/** Da dove viene un file: resta accanto al file e dentro al progetto. */
struct Source
{
    Tone tone;
    Model model;

    bool isValid() const                    { return tone.id != 0; }

    /** Il tipo come lo scrivono i file .nam, vuoto se il catalogo non lo dice. */
    juce::String getNamGear() const;

    static Source fromJson (const juce::String&);
    juce::String toJson() const;
};

/** L'origine di un file scaricato, vuota per gli altri. Il testo e' quello di Source::toJson. */
juce::String readSource (const juce::File&);

/** Il file che la contiene: chi elimina il modello elimina anche lui. */
juce::File getSourceFile (const juce::File&);

struct Status
{
    juce::String error;
    bool signedOut = false;                 ///< bisogna rifare l'accesso
    bool cancelled = false;                 ///< l'utente ha rinunciato: niente da dire

    bool ok() const                         { return error.isEmpty() && ! signedOut && ! cancelled; }
};

template <typename Type>
using Callback = std::function<void (const Status&, const Type&)>;

enum class List { favourites, downloaded, created, trending, latest };

struct Config
{
    juce::String address { "https://www.tone3000.com" };
    juce::String key;                               ///< la "publishable key", che puo' stare nel programma
    juce::File modelsFolder, cabinetsFolder;        ///< dove finiscono i file scaricati
    juce::File privateFolder;                       ///< accesso e immagini
    std::function<bool (const juce::String&)> openBrowser;
};

/** Su Linux e macOS scrivere a chi ha gia' chiuso la connessione ferma tutto il programma: il thread che
    la chiama riceve invece un errore, fino a quando finisce. */
void ignoreBrokenPipes();

/** Le chiamate partono dal thread dei messaggi e lavorano in sottofondo; le risposte tornano sul
    thread dei messaggi. Distruggere il Client annulla tutto: nessuna risposta arriva dopo. */
class Client
{
public:
    explicit Client (Config);
    ~Client();

    static Config getDefaultConfig (tracktion::Engine&);

    /** Falso se questa copia di Ondaria non ha una chiave. */
    bool isAvailable() const;
    bool isSignedIn() const;
    void signOut();

    /** Apre il browser su TONE3000, dove si accede e si sceglie. Una scelta alla volta: la nuova
        annulla quella di prima. gears: "amp_amp-cab", vuoto per tutti. */
    void chooseInBrowser (const juce::String& format, const juce::String& gears, Callback<Tone>);
    bool isChoosing() const;
    void reopenBrowser();
    void cancelChoosing();

    void getUser (Callback<User>);
    void getTones (List, Callback<std::vector<Tone>>);
    void getModels (const Tone&, Callback<std::vector<Model>>);

    /** Scarica un modello nella libreria, con la sua origine accanto. Senza un modello prende il
        primo del suono. Uno gia' scaricato non si scarica di nuovo. */
    void download (const Tone&, const Model&, Callback<juce::File>);

    /** Un'immagine del catalogo, rimpicciolita. keep la conserva sul disco: per i suoni in uso. */
    void getImage (const juce::String& url, bool keep, Callback<juce::Image>);

private:
    struct State;
    std::shared_ptr<State> state;
    juce::ThreadPool work, browser;

    template <typename Type, typename Job>
    void run (juce::ThreadPool&, Callback<Type>, Job&&);
};

} // namespace sonora::tone3000
