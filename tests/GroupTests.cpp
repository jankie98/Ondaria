/*
    Sonora - test dei gruppi di tracce e degli effetti sul Master.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/Automation.h"
#include "session/Chain.h"
#include "session/Export.h"
#include "session/Freeze.h"
#include "session/Groups.h"
#include "session/Racks.h"
#include "session/Session.h"
#include "session/Sidechain.h"
#include "session/Tasks.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

namespace chain = sonora::chain;
namespace groups = sonora::groups;
namespace racks = sonora::racks;
namespace session = sonora::session;
namespace sidechain = sonora::sidechain;

/** Due secondi di seno, muto prima di from. */
juce::File writeTone (const juce::File& f, float level, float hz, double from = 0.0)
{
    juce::WavAudioFormat wav;
    auto stream = std::unique_ptr<juce::OutputStream> (f.createOutputStream().release());
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0)
                                                                              .withNumChannels (2)
                                                                              .withBitsPerSample (24));
    juce::AudioBuffer<float> buffer (2, 2 * 44100);
    buffer.clear();

    for (int i = (int) (from * 44100.0); i < buffer.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            buffer.setSample (ch, i, level * std::sin (juce::MathConstants<float>::twoPi * hz * (float) i / 44100.0f));

    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    return f;
}

struct GroupTests final : public juce::UnitTest
{
    GroupTests() : UnitTest ("Gruppi", "Sonora") {}

    void runTest() override
    {
        te::Engine engine ("SonoraGroupTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);

        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("sonora-group-test");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto projectFile = dir.getChildFile ("Gruppi.tracktionedit");

        auto edit = te::createEmptyEdit (engine, projectFile);
        edit->ensureNumberOfAudioTracks (4);
        session::ensureGrid (*edit);
        session::setUpFilePaths (*edit);
        auto& um = edit->getUndoManager();
        edit->getMasterVolumePlugin()->setVolumeDb (0.0f);

        // Livelli diversi, cosi' dal picco si capisce chi suona
        const char* names[] { "Uno", "Due", "Tre", "Quattro" };
        const float levels[] { 0.4f, 0.2f, 0.1f, 0.05f };

        for (int i = 0; i < 4; ++i)
        {
            auto t = te::getAudioTracks (*edit)[i];
            t->setName (names[i]);
            t->insertWaveClip (names[i], writeTone (dir.getChildFile (juce::String (names[i]) + ".wav"), levels[i], 441.0f),
                               { { 0_tp, 2_tp } }, false);
        }

        auto track = [&] (const char* name) -> te::AudioTrack&
        {
            for (auto t : te::getAudioTracks (*edit))
                if (t->getName() == name)
                    return *t;

            jassertfalse;
            return *te::getAudioTracks (*edit).getFirst();
        };

        // I nomi in ordine, con le tracce dei gruppi fra parentesi
        auto layout = [&]
        {
            juce::StringArray parts;

            for (auto t : te::getTopLevelTracks (*edit))
            {
                if (t->isAudioTrack())
                    parts.add (t->getName());

                if (auto g = dynamic_cast<te::FolderTrack*> (t))
                {
                    juce::StringArray inside;

                    for (auto child : groups::getTracks (*g))
                        inside.add (child->getName());

                    parts.add (g->getName() + "(" + inside.joinIntoString (" ") + ")");
                }
            }

            return parts.joinIntoString (" ");
        };

        auto readPeak = [&] (const juce::File& f, double from = 0.2, double to = 1.8)
        {
            std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));

            if (reader == nullptr)
                return -1.0f;

            juce::AudioBuffer<float> b (2, (int) ((to - from) * reader->sampleRate));
            reader->read (&b, 0, b.getNumSamples(), (juce::int64) (from * reader->sampleRate), true, true);
            return b.getMagnitude (0, b.getNumSamples());
        };

        auto renderMix = [&]
        {
            auto out = dir.getChildFile ("mix.wav");
            out.deleteFile();
            edit->dispatchPendingUpdatesSynchronously();

            te::RenderSpecification spec;
            spec.format = te::RenderFormat::wav;
            spec.destination = out;
            spec.sampleRate = 44100.0;
            spec.bitDepth = 24;
            spec.time = te::TimeRange (0_tp, 2_tp);
            auto job = te::createRenderJob (*edit, spec);
            expect (job.has_value());

            if (job)
            {
                // renderToFile vuole le tracce scritte: tutte, gruppi compresi
                job->params.tracksToDo.setRange (0, te::getAllTracks (*edit).size(), true);
                te::Renderer::renderToFile ("Gruppi", job->params);
            }

            return out;
        };

        auto mixPeak = [&] { return readPeak (renderMix()); };

        // Un device che cambia il livello di una quantita' nota
        auto addGain = [&] (te::Track& t, float db)
        {
            auto p = edit->getPluginCache().createNewPlugin (te::EqualiserPlugin::xmlTypeName, {});
            expect (chain::insert (t, p, {}));
            auto eq = dynamic_cast<te::EqualiserPlugin*> (p.get());
            eq->loGain->setParameter (db, juce::sendNotification);
            eq->loFreq->setParameter (8000.0f, juce::sendNotification);
            return p;
        };

        auto& master = *edit->getMasterTrack();

        beginTest ("Un device sul Master cambia tutto il mix");
        {
            expectWithinAbsoluteError (mixPeak(), 0.75f, 0.01f);
            um.beginNewTransaction();
            auto p = addGain (master, -12.0f);
            expectEquals (chain::getDevices (master).size(), 1);
            expect (p->getOwnerTrack() == &master);
            expect (chain::placeOf (*p).position == 0);
            expect (chain::getFader (master) == edit->getMasterVolumePlugin().get());
            expect (! chain::canSend (master));
            expectLessThan (mixPeak(), 0.35f);

            um.undo();
            expect (chain::getDevices (master).isEmpty());
            expectWithinAbsoluteError (mixPeak(), 0.75f, 0.01f);
        }

        beginTest ("Un device passa dalla traccia al Master e ritorno, anche in un rack");
        {
            um.beginNewTransaction();
            auto p = addGain (track ("Uno"), -12.0f);
            expect (chain::move (master, *p, {}));
            expect (chain::getDevices (track ("Uno")).isEmpty());
            expect (chain::getDevices (master).contains (p.get()));

            auto rack = racks::group (master, chain::getDevices (master));
            expect (rack != nullptr && racks::isRack (*rack));
            expectLessThan (mixPeak(), 0.35f);
            expect (racks::ungroup (*rack));
            expect (chain::getDevices (master).contains (p.get()));

            expect (chain::move (track ("Uno"), *p, {}));
            expect (chain::getDevices (master).isEmpty());
            p->deleteFromParent();
        }

        beginTest ("Raggruppare tiene ordine, clip e suono");
        {
            um.beginNewTransaction();
            auto g = groups::group ({ &track ("Tre"), &track ("Due") }, "Coppia");
            expect (g != nullptr);
            expectEquals (layout(), juce::String ("Uno Coppia(Due Tre) Quattro"));
            expect (groups::getGroupOf (track ("Due")) == g);
            expectEquals (track ("Due").getClips().size(), 1);
            expectWithinAbsoluteError (mixPeak(), 0.75f, 0.01f);

            juce::String why;
            expect (! groups::canGroup ({ &track ("Due") }, &why));
            expect (why.isNotEmpty());

            um.undo();
            expectEquals (layout(), juce::String ("Uno Due Tre Quattro"));
            um.redo();
            expectEquals (layout(), juce::String ("Uno Coppia(Due Tre) Quattro"));
        }

        auto coppia = [&]() -> te::FolderTrack& { return *groups::getGroups (*edit).front(); };

        beginTest ("Fader, muto, solo e device del gruppo valgono per tutte le sue tracce");
        {
            auto& g = coppia();
            chain::getFader (g)->setVolumeDb (-60.0f);
            expectWithinAbsoluteError (mixPeak(), 0.45f, 0.01f);
            chain::getFader (g)->setVolumeDb (0.0f);

            g.setMute (true);
            expectWithinAbsoluteError (mixPeak(), 0.45f, 0.01f);
            g.setMute (false);

            g.setSolo (true);
            expectWithinAbsoluteError (mixPeak(), 0.3f, 0.01f);
            g.setSolo (false);

            track ("Due").setSolo (true);
            expectWithinAbsoluteError (mixPeak(), 0.2f, 0.01f);
            track ("Due").setSolo (false);

            um.beginNewTransaction();
            addGain (g, -12.0f);
            expectEquals (chain::getDevices (g).size(), 1);
            const auto peak = mixPeak();
            expect (peak > 0.5f && peak < 0.62f, "picco " + juce::String (peak));
            um.undo();
            expect (chain::getDevices (g).isEmpty());
        }

        beginTest ("Il gruppo ha le sue mandate");
        {
            um.beginNewTransaction();
            auto back = chain::addReturn (*edit, chain::ReturnKind::empty);
            expect (back != nullptr);
            expect (groups::getGroupOf (*back) == nullptr);
            expect (! groups::canGroup ({ back }));
            expect (! groups::addTrack (coppia(), *back));

            chain::setSendDb (coppia(), 0, -6.0f);
            expectWithinAbsoluteError (chain::getSendDb (coppia(), 0), -6.0f, 0.1f);
            expectWithinAbsoluteError (mixPeak(), 0.90f, 0.01f);
            session::deleteTrack (*back);
            expect (chain::getSend (coppia(), 0) == nullptr);
        }

        beginTest ("Il compressore del gruppo e del Master segue una traccia");
        {
            um.beginNewTransaction();
            auto& kick = track ("Quattro");
            kick.getClips().getFirst()->removeFromParent();
            kick.insertWaveClip ("cassa", writeTone (dir.getChildFile ("cassa.wav"), 0.9f, 3000.0f, 1.0), { { 0_tp, 2_tp } }, false);
            chain::getFader (kick)->setVolumeDb (-20.0f);

            for (te::Track* t : { (te::Track*) &coppia(), (te::Track*) &master })
            {
                auto p = edit->getPluginCache().createNewPlugin (te::CompressorPlugin::xmlTypeName, {});
                expect (chain::insert (*t, p, {}));
                expect (sidechain::isSupported (*p));
                expectEquals ((int) sidechain::getAvailableSources (*p).size(), 4);
                sidechain::setSource (*p, &kick);
                expect (sidechain::getSource (*p) == &kick);

                auto c = dynamic_cast<te::CompressorPlugin*> (p.get());
                c->thresholdGain.setParameter (0.02f, juce::sendNotification);
                c->ratio.setParameter (0.0f, juce::sendNotification);
                c->attackMs.setParameter (1.0f, juce::sendNotification);

                const auto out = renderMix();
                expectLessThan (readPeak (out, 1.4, 1.8), readPeak (out, 0.3, 0.8) - 0.03f);

                sidechain::forgetTrack (kick);
                expect (sidechain::getSource (*p) == nullptr);
                p->deleteFromParent();
            }

            // Come prima, per i test che seguono
            chain::getFader (kick)->setVolumeDb (0.0f);
            kick.getClips().getFirst()->removeFromParent();
            kick.insertWaveClip ("Quattro", dir.getChildFile ("Quattro.wav"), { { 0_tp, 2_tp } }, false);
            expectWithinAbsoluteError (mixPeak(), 0.75f, 0.01f);
        }

        beginTest ("Una traccia si congela anche se il suo gruppo e' muto");
        {
            coppia().setMute (true);
            expect (sonora::freeze::freeze (track ("Due")).wasOk());
            expect (coppia().isMuted (false));
            expectWithinAbsoluteError (readPeak (te::TemporaryFileManager::getFreezeFileForTrack (track ("Due"))), 0.2f, 0.01f);
            sonora::freeze::unfreeze (track ("Due"));
            coppia().setMute (false);
            expectWithinAbsoluteError (mixPeak(), 0.75f, 0.01f);
        }

        beginTest ("Gli stem comprendono il gruppo e lasciano fuori gli effetti del Master");
        {
            um.beginNewTransaction();
            auto onGroup = addGain (coppia(), -12.0f), onMaster = addGain (master, -12.0f);
            edit->dispatchPendingUpdatesSynchronously();

            sonora::exporting::Settings s;
            s.stems = true;
            s.format = sonora::exporting::Format::wav;
            s.sampleRate = 44100.0;
            s.destination = dir.getChildFile ("stem");
            std::vector<te::PlannedRenderJob> jobs;
            expect (sonora::exporting::planJobs (*edit, s, jobs).wasOk());
            juce::StringArray jobNames;
            std::vector<float> peaks;

            for (auto& j : jobs)
            {
                jobNames.add (j.name);
                te::Renderer::renderToFile (j.name, j.params);
                peaks.push_back (readPeak (j.params.destFile));
            }

            expectEquals (jobNames.joinIntoString (" "), juce::String ("Uno Coppia Due Tre Quattro"));

            if (peaks.size() == 5)
            {
                expectWithinAbsoluteError (peaks[0], 0.4f, 0.01f);
                expect (peaks[1] > 0.05f && peaks[1] < 0.17f, "gruppo " + juce::String (peaks[1]));
                expectWithinAbsoluteError (peaks[2], 0.2f, 0.01f);
                expectWithinAbsoluteError (peaks[3], 0.1f, 0.01f);
            }

            onGroup->deleteFromParent();
            onMaster->deleteFromParent();
        }

        beginTest ("Una traccia nuova nasce fuori dal gruppo, anche se e' in fondo");
        {
            um.beginNewTransaction();
            expect (groups::addTrack (coppia(), track ("Quattro")));
            expectEquals (layout(), juce::String ("Uno Coppia(Due Tre Quattro)"));
            auto added = session::addTrack (*edit);
            added->setName ("Cinque");
            expectEquals (layout(), juce::String ("Uno Coppia(Due Tre Quattro) Cinque"));
            session::deleteTrack (*added);
            groups::removeTrack (track ("Quattro"));
            expectEquals (layout(), juce::String ("Uno Coppia(Due Tre) Quattro"));
        }

        beginTest ("Chiuso nasconde le sue tracce, e si ritrova riaprendo il progetto");
        {
            expectEquals ((int) groups::getVisibleTracks (*edit).size(), 5);
            groups::setOpen (coppia(), false);
            expectEquals ((int) groups::getVisibleTracks (*edit).size(), 3);

            te::EditFileOperations (*edit).save (true, true, false);
            auto again = session::loadEdit (engine, projectFile);
            expect (again != nullptr);

            if (again != nullptr)
            {
                expectEquals ((int) groups::getGroups (*again).size(), 1);
                expect (! groups::isOpen (*groups::getGroups (*again).front()));
                expectEquals ((int) groups::getTracks (*groups::getGroups (*again).front()).size(), 2);
            }

            groups::setOpen (coppia(), true);
        }

        beginTest ("Le automazioni del gruppo");
        {
            um.beginNewTransaction();
            auto params = sonora::automation::getParameters (coppia());
            expect (params.size() >= 2);
            sonora::automation::addPoint (*params[0].param, 0_tp, 0.0f);
            expect (sonora::automation::hasAutomation (coppia()));
            expectWithinAbsoluteError (mixPeak(), 0.45f, 0.01f);
            sonora::automation::clear (*params[0].param);
            chain::getFader (coppia())->setVolumeDb (0.0f);
        }

        beginTest ("Lo stato di una scena guarda solo le tracce del gruppo");
        {
            um.beginNewTransaction();
            session::createMidiClip (*session::getSlot (track ("Uno"), 0), 2);
            expectEquals (groups::getSceneState (coppia(), 0).bars, 0);
            session::createMidiClip (*session::getSlot (track ("Tre"), 0), 1);
            expectEquals (groups::getSceneState (coppia(), 0).bars, 1);
            expectEquals (session::getSceneState (*edit, 0).bars, 2);
        }

        beginTest ("Separare e svuotare");
        {
            um.beginNewTransaction();
            groups::ungroup (coppia());
            expectEquals (layout(), juce::String ("Uno Due Tre Quattro"));
            um.undo();
            expectEquals (layout(), juce::String ("Uno Coppia(Due Tre) Quattro"));

            um.beginNewTransaction();
            groups::removeTrack (track ("Tre"));
            expectEquals (layout(), juce::String ("Uno Coppia(Due) Tre Quattro"));
            session::deleteTrack (track ("Due"));
            expectEquals (layout(), juce::String ("Uno Tre Quattro"));
            um.undo();

            while (layout() != "Uno Coppia(Due Tre) Quattro" && um.undo()) {}

            um.beginNewTransaction();
            groups::deleteGroup (coppia());
            expectEquals (layout(), juce::String ("Uno Quattro"));
            um.undo();
            expectEquals (layout(), juce::String ("Uno Coppia(Due Tre) Quattro"));
        }

        edit.reset();
        dir.deleteRecursively();
    }
};

static GroupTests groupTests;

} // namespace
