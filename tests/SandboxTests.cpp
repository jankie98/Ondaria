/*
    Sonora - test dei plugin isolati (un processo per plugin).
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <juce_audio_processors/juce_audio_processors.h>

#include "host/ClapPluginFormat.h"
#include "host/SandboxedPlugin.h"

namespace
{
namespace sandbox = sonora::sandbox;

const juce::File gainPlugin       { SONORA_TEST_GAIN_PLUGIN };
const juce::File loadCrashPlugin  { SONORA_TEST_CRASH_PLUGIN };
const juce::File processCrashPlugin { SONORA_TEST_PROCESS_CRASH_PLUGIN };
const juce::File slowPlugin       { SONORA_TEST_SLOW_PLUGIN };
const juce::File hostExecutable   { SONORA_SCANNER_PATH };

juce::PluginDescription describe (const juce::File& file)
{
    sonora::ClapPluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, file.getFullPathName());
    return found.isEmpty() ? juce::PluginDescription() : *found[0];
}

/** Il plugin che va in crash appena caricato non si puo' descrivere qui (porterebbe giu'
    i test): la descrizione la scriviamo a mano. */
juce::PluginDescription describeWithoutLoading (const juce::File& file)
{
    juce::PluginDescription d;
    d.name = file.getFileNameWithoutExtension();
    d.pluginFormatName = "CLAP";
    d.fileOrIdentifier = file.getFullPathName();
    d.uniqueId = 1;
    return d;
}

struct SandboxTests final : public juce::UnitTest
{
    SandboxTests() : UnitTest ("Plugin isolati", "Sonora") {}

    void runTest() override
    {
        constexpr double rate = 48000.0;
        constexpr int block = 256;

        beginTest ("Il plugin si carica in un processo separato");
        juce::String error;
        auto instance = sandbox::createIsolatedInstance (describe (gainPlugin), rate, block, error, hostExecutable);
        expect (instance != nullptr, error);

        if (instance == nullptr)
            return;

        expect (sandbox::isIsolated (instance.get()));
        expect (! sandbox::hasCrashed (instance.get()));

        beginTest ("Descrizione, bus, latenza e parametri come il plugin vero");
        {
            juce::PluginDescription d;
            instance->fillInPluginDescription (d);
            expectEquals (d.name, juce::String ("Test Gain"));
            expectEquals (d.pluginFormatName, juce::String ("CLAP"));
            expectEquals (instance->getTotalNumInputChannels(), 2);
            expectEquals (instance->getTotalNumOutputChannels(), 2);
            expect (instance->acceptsMidi());

            instance->prepareToPlay (rate, block);
            expectEquals (instance->getLatencySamples(), 16 + block);   // la sua, piu' un blocco per l'isolamento

            auto& params = instance->getParameters();
            expectEquals (params.size(), 1);

            auto* gain = dynamic_cast<juce::HostedAudioProcessorParameter*> (params[0]);
            expect (gain != nullptr);
            expectEquals (gain->getName (32), juce::String ("Gain"));
            expectEquals (gain->getParameterID(), juce::String ("7"));
            expectWithinAbsoluteError (gain->getValue(), 0.5f, 1.0e-6f);
            expectEquals (gain->getText (0.5f, 32), juce::String ("x1.00"));
        }

        // Offline la DAW aspetta il plugin: i risultati non dipendono dalla velocita' della macchina
        instance->setNonRealtime (true);

        // Le uscite arrivano un blocco dopo: si manda lo stesso ingresso due volte
        auto processConstant = [&] (float input, juce::MidiBuffer& midi)
        {
            juce::AudioBuffer<float> buffer (2, block);

            for (int pass = 0; pass < 2; ++pass)
            {
                for (int ch = 0; ch < 2; ++ch)
                    juce::FloatVectorOperations::fill (buffer.getWritePointer (ch), input, block);

                if (pass == 1)
                    midi.clear();

                instance->processBlock (buffer, midi);
            }

            return buffer;
        };

        beginTest ("Audio e parametri attraverso i processi");
        {
            juce::MidiBuffer midi;
            auto out = processConstant (0.8f, midi);
            expectWithinAbsoluteError (out.getSample (0, 10), 0.8f, 1.0e-6f);

            auto* gain = instance->getParameters()[0];
            gain->setValueNotifyingHost (0.25f);   // gain 0.5
            out = processConstant (0.8f, midi);
            expectWithinAbsoluteError (out.getSample (0, 10), 0.4f, 1.0e-6f);
            expectWithinAbsoluteError (out.getSample (1, block - 1), 0.4f, 1.0e-6f);

            // Il testo del valore nuovo arriva dal plugin
            expectWithinAbsoluteError (gain->getValue(), 0.25f, 1.0e-6f);

            for (int i = 0; i < 100 && gain->getText (0.25f, 32) != "x0.50"; ++i)
                juce::Thread::sleep (10);

            expectEquals (gain->getText (0.25f, 32), juce::String ("x0.50"));
        }

        beginTest ("Note in ingresso e in uscita");
        {
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 5);
            midi.addEvent (juce::MidiMessage::noteOff (1, 60), 100);
            processConstant (0.0f, midi);

            int noteOns = 0, noteOffs = 0;

            for (const auto m : midi)
            {
                if (m.getMessage().isNoteOn())  { ++noteOns;  expectEquals (m.samplePosition, 5); expectEquals (m.getMessage().getNoteNumber(), 60); }
                if (m.getMessage().isNoteOff()) { ++noteOffs; expectEquals (m.samplePosition, 100); }
            }

            expectEquals (noteOns, 1);
            expectEquals (noteOffs, 1);
        }

        beginTest ("Blocchi piu' grandi del massimo condiviso");
        {
            juce::AudioBuffer<float> buffer (2, 10000);
            buffer.clear();
            buffer.setSample (0, 9000, 1.0f);
            juce::MidiBuffer midi;
            instance->processBlock (buffer, midi);
            expectWithinAbsoluteError (buffer.getSample (0, 9000 + block), 0.5f, 1.0e-6f);
            expectEquals (buffer.getSample (0, 9000), 0.0f);
        }

        beginTest ("Pezzi di lunghezza diversa: il ritardo resta sempre un blocco");
        {
            juce::AudioBuffer<float> source (2, 8 * block), result (2, 8 * block);
            juce::Random random (5);

            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < source.getNumSamples(); ++i)
                    source.setSample (ch, i, random.nextFloat() - 0.5f);

            for (int done = 0, turn = 0; done < source.getNumSamples(); ++turn)
            {
                const int sizes[] = { 1, 32, 100, block, 7 };
                const int num = juce::jmin (sizes[turn % 5], source.getNumSamples() - done);
                juce::AudioBuffer<float> piece (2, num);
                juce::MidiBuffer midi;

                for (int ch = 0; ch < 2; ++ch)
                    piece.copyFrom (ch, 0, source, ch, done, num);

                instance->processBlock (piece, midi);

                for (int ch = 0; ch < 2; ++ch)
                    result.copyFrom (ch, done, piece, ch, 0, num);

                done += num;
            }

            float worst = 0.0f;

            for (int ch = 0; ch < 2; ++ch)
                for (int i = block; i < source.getNumSamples(); ++i)
                    worst = juce::jmax (worst, std::abs (result.getSample (ch, i) - 0.5f * source.getSample (ch, i - block)));

            expectWithinAbsoluteError (worst, 0.0f, 1.0e-6f);
        }

        beginTest ("Una manopola che si muove in fretta non torna indietro");
        {
            instance->setNonRealtime (false);
            auto* gain = instance->getParameters()[0];
            juce::AudioBuffer<float> buffer (2, block);
            juce::MidiBuffer midi;
            int jumps = 0;

            for (int i = 0; i <= 100; ++i)
            {
                const float v = 0.25f + 0.002f * (float) i;
                gain->setValueNotifyingHost (v);
                instance->processBlock (buffer, midi);
                juce::Thread::sleep (1);
                jumps += std::abs (gain->getValue() - v) > 1.0e-6f ? 1 : 0;
            }

            expectEquals (jumps, 0);
            gain->setValueNotifyingHost (0.25f);
            instance->setNonRealtime (true);
            processConstant (0.0f, midi);
        }

        beginTest ("Stato salvato e ripristinato");
        {
            juce::MemoryBlock state;
            instance->getStateInformation (state);
            expect (state.toString().startsWith ("gain=0.5"), state.toString());

            const juce::String newState ("gain=2.0");
            instance->setStateInformation (newState.toRawUTF8(), (int) newState.getNumBytesAsUTF8());

            juce::MidiBuffer midi;
            auto out = processConstant (0.25f, midi);
            expectWithinAbsoluteError (out.getSample (0, 0), 0.5f, 1.0e-6f);

            // Il parametro nella DAW segue lo stato nuovo
            expectWithinAbsoluteError (instance->getParameters()[0]->getValue(), 1.0f, 1.0e-6f);
        }

        beginTest ("Finestra del plugin");
        {
            expect (! instance->hasEditor());
        }

        instance.reset();

        beginTest ("Un plugin che va in crash mentre si carica non porta giu' la DAW");
        {
            juce::String loadError;
            auto crashed = sandbox::createIsolatedInstance (describeWithoutLoading (loadCrashPlugin), rate, block, loadError, hostExecutable);
            expect (crashed == nullptr);
            expect (loadError.isNotEmpty());
            logMessage ("Errore: " + loadError);
        }

        beginTest ("Un plugin che va in crash mentre suona: silenzio e avviso");
        {
            juce::String crashedName;
            sandbox::setCrashCallback ([&] (const juce::String& n) { crashedName = n; });

            juce::String loadError;
            auto fragile = sandbox::createIsolatedInstance (describe (processCrashPlugin), rate, block, loadError, hostExecutable);
            expect (fragile != nullptr, loadError);

            if (fragile != nullptr)
            {
                fragile->setNonRealtime (true);
                fragile->prepareToPlay (rate, block);

                juce::AudioBuffer<float> buffer (2, block);
                juce::MidiBuffer midi;
                buffer.clear();
                buffer.setSample (0, 0, 0.5f);
                fragile->processBlock (buffer, midi);
                fragile->processBlock (buffer, midi);
                expectWithinAbsoluteError (buffer.getSample (0, 0), 0.5f, 1.0e-6f);
                fragile->setNonRealtime (false);

                // Gain oltre 1,5: il plugin di prova chiama abort()
                fragile->getParameters()[0]->setValueNotifyingHost (0.9f);

                const auto start = juce::Time::getMillisecondCounter();

                for (int i = 0; i < 1000 && ! sandbox::hasCrashed (fragile.get()); ++i)
                {
                    // Nell'app il ciclo dei messaggi gira sempre: e' li' che arriva la notizia del crash
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
                    buffer.clear();
                    buffer.setSample (0, 0, 0.5f);
                    fragile->processBlock (buffer, midi);
                }

                expect (sandbox::hasCrashed (fragile.get()));
                // Un abort() su Windows non passa dal gestore dei crash e il sistema puo' trattenere il
                // processo: li' vale il limite dei plugin bloccati, 5 secondi
               #if JUCE_WINDOWS
                const juce::uint32 limit = 8000;
               #else
                const juce::uint32 limit = 1000;
               #endif
                const auto elapsed = juce::Time::getMillisecondCounter() - start;
                expect (elapsed < limit, juce::String (elapsed) + " ms");
                logMessage ("Crash rilevato in " + juce::String (juce::Time::getMillisecondCounter() - start) + " ms");

                buffer.setSample (0, 0, 0.5f);
                fragile->processBlock (buffer, midi);
                expectEquals (buffer.getMagnitude (0, block), 0.0f);

                // Lo stato resta l'ultimo buono, per non perderlo nel progetto
                juce::MemoryBlock state;
                fragile->getStateInformation (state);
                expect (state.toString().startsWith ("gain="), state.toString());

                juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
                expectEquals (crashedName, juce::String ("Test Crash"));
            }

            sandbox::setCrashCallback (nullptr);
        }

        beginTest ("Un accesso a memoria non valida si nota subito, su ogni sistema");
        {
            juce::String loadError;
            auto fragile = sandbox::createIsolatedInstance (describe (processCrashPlugin), rate, block, loadError, hostExecutable);
            expect (fragile != nullptr, loadError);

            if (fragile != nullptr)
            {
                fragile->prepareToPlay (rate, block);
                fragile->getParameters()[0]->setValueNotifyingHost (1.0f);   // gain 2
                juce::AudioBuffer<float> buffer (2, block);
                juce::MidiBuffer midi;
                const auto start = juce::Time::getMillisecondCounter();

                for (int i = 0; i < 1000 && ! sandbox::hasCrashed (fragile.get()); ++i)
                {
                    buffer.clear();
                    fragile->processBlock (buffer, midi);
                    juce::Thread::sleep (5);
                }

                const auto elapsed = juce::Time::getMillisecondCounter() - start;
                expect (sandbox::hasCrashed (fragile.get()));
                expect (elapsed < 2000, juce::String (elapsed) + " ms");
                logMessage ("Accesso non valido rilevato in " + juce::String (elapsed) + " ms");
                juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
            }
        }

        beginTest ("Un plugin lento o bloccato non fa mai aspettare il thread audio");
        {
            juce::String loadError;
            auto slow = sandbox::createIsolatedInstance (describe (slowPlugin), rate, block, loadError, hostExecutable);
            expect (slow != nullptr, loadError);

            if (slow != nullptr)
            {
                slow->prepareToPlay (rate, block);
                juce::AudioBuffer<float> buffer (2, block);
                double worst = 0.0;
                int noteOffs = 0;

                // Come il motore: un blocco ogni 5,3 ms, con un segnale costante in ingresso
                auto play = [&] (int ms, juce::MidiBuffer firstMidi = {})
                {
                    const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
                    auto midi = firstMidi;

                    while (juce::Time::getMillisecondCounterHiRes() < end && ! sandbox::hasCrashed (slow.get()))
                    {
                        for (int ch = 0; ch < 2; ++ch)
                            juce::FloatVectorOperations::fill (buffer.getWritePointer (ch), 0.5f, block);

                        const auto before = juce::Time::getMillisecondCounterHiRes();
                        slow->processBlock (buffer, midi);
                        worst = juce::jmax (worst, juce::Time::getMillisecondCounterHiRes() - before);

                        for (const auto m : midi)
                            noteOffs += m.getMessage().isNoteOff() ? 1 : 0;

                        midi.clear();
                        juce::Thread::sleep (5);
                    }
                };

                // Su una macchina carica un singolo blocco puo' arrivare tardi: conta che il suono torni
                auto playUntil = [&] (float expected)
                {
                    for (int i = 0; i < 60; ++i)
                    {
                        play (50);

                        if (std::abs (buffer.getSample (0, 0) - expected) < 1.0e-6f)
                            return true;
                    }

                    return false;
                };

                expect (playUntil (0.5f));

                // Una pausa di 0,7 s: silenzio, poi si riprende da solo e la nota si spegne
                juce::MidiBuffer noteOn, noteOff;
                noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
                noteOff.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                slow->getParameters()[0]->setValueNotifyingHost (0.6f);   // gain 1.2
                play (450, noteOn);
                expectEquals (buffer.getMagnitude (0, block), 0.0f);
                play (50, noteOff);     // a coda piena
                expect (playUntil (0.6f));
                expect (! sandbox::hasCrashed (slow.get()));
                expectEquals (noteOffs, 1);
                expect (sandbox::getLateBlocks (slow.get()) > 20, juce::String (sandbox::getLateBlocks (slow.get())));   // per la diagnostica
                logMessage ("Attesa peggiore del thread audio con il plugin in pausa: " + juce::String (worst, 2) + " ms");

                // Bloccato per sempre: silenzio, poi si dichiara perso
                slow->getParameters()[0]->setValueNotifyingHost (0.9f);   // gain 1.8
                const auto start = juce::Time::getMillisecondCounter();
                play (9000);
                expect (sandbox::hasCrashed (slow.get()));
                logMessage ("Blocco rilevato in " + juce::String (juce::Time::getMillisecondCounter() - start)
                            + " ms, attesa peggiore del thread audio: " + juce::String (worst, 2) + " ms");

                // Prima erano 250 ms o piu' per blocco. Il limite e' largo: le macchine della CI sono condivise
                expect (worst < 100.0, juce::String (worst));
                juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
            }
        }

        beginTest ("Scelta dei plugin da isolare");
        {
            auto d = describe (gainPlugin);
            sandbox::setPolicy (sandbox::Policy::chosen);
            expect (! sandbox::shouldIsolate (d));
            sandbox::setChosen (d, true);
            expect (sandbox::shouldIsolate (d));
            sandbox::setPolicy (sandbox::Policy::none);
            expect (! sandbox::shouldIsolate (d));
            sandbox::setPolicy (sandbox::Policy::all);
            sandbox::setChosen (d, false);
            expect (sandbox::shouldIsolate (d));
            sandbox::setPolicy (sandbox::Policy::chosen);
        }
    }
};

SandboxTests sandboxTests;
} // namespace
