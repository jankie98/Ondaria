/*
    Sonora - test delle sessioni di riferimento e della prova di durata.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "HostedPlayer.h"
#include "session/Automation.h"
#include "session/Endurance.h"
#include "session/ProjectFile.h"
#include "session/Reference.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

namespace en = sonora::endurance;
namespace pf = sonora::projectfile;
namespace rf = sonora::reference;

struct Level { float peak = 0.0f, rms = 0.0f; bool finite = true; };

Level levelOf (te::Engine& engine, const juce::File& f)
{
    Level l;
    std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));

    if (reader == nullptr)
        return { 0.0f, 0.0f, false };

    juce::AudioBuffer<float> b ((int) reader->numChannels, (int) reader->lengthInSamples);
    reader->read (&b, 0, b.getNumSamples(), 0, true, true);

    for (int ch = 0; ch < b.getNumChannels(); ++ch)
    {
        l.peak = juce::jmax (l.peak, b.getMagnitude (ch, 0, b.getNumSamples()));
        l.rms = juce::jmax (l.rms, b.getRMSLevel (ch, 0, b.getNumSamples()));
    }

    l.finite = std::isfinite (l.peak) && std::isfinite (l.rms);
    return l;
}

/** Tracce, effetti e valori dei parametri, in testo: due progetti uguali danno lo stesso testo. */
juce::String describe (te::Edit& edit)
{
    juce::StringArray s;

    for (auto t : te::getAudioTracks (edit))
    {
        s.add (t->getName() + ", clip " + juce::String (t->getClips().size()));

        for (auto p : t->pluginList)
        {
            s.add ("  " + p->getPluginType());

            for (auto param : p->getAutomatableParameters())
                s.add ("    " + param->paramID + " " + juce::String (param->getCurrentBaseValue(), 3)
                        + " punti " + juce::String (param->getCurve().getNumPoints()));
        }
    }

    return s.joinIntoString ("\n");
}

class ReferenceTests : public juce::UnitTest
{
public:
    ReferenceTests() : juce::UnitTest ("Riferimento", "Sonora") {}

    void runTest() override
    {
        testSession (rf::Kind::acoustic, 8);
        testSession (rf::Kind::electric, 7);
        testEndurance();
    }

private:
    void testSession (rf::Kind kind, int numTracks)
    {
        te::Engine engine { "SonoraReferenceTests" };
        auto dir = juce::File::createTempFile ("riferimento");
        dir.createDirectory();
        const auto file = dir.getChildFile (rf::nameOf (kind) + pf::extension);
        juce::String before;

        beginTest (rf::nameOf (kind) + ": si crea e si salva");
        {
            auto edit = pf::create (engine, file);
            const auto r = rf::build (*edit, kind);
            expect (r.wasOk(), r.getErrorMessage());
            expectEquals (te::getAudioTracks (*edit).size(), numTracks);
            expect (edit->getTransport().looping);
            before = describe (*edit);
            const auto saved = pf::save (*edit);
            expect (saved.wasOk(), saved.getErrorMessage());
        }

        beginTest (rf::nameOf (kind) + ": si riapre uguale, e ogni traccia suona");
        {
            auto opened = pf::open (engine, file);
            expect (opened.edit != nullptr, opened.error);

            if (opened.edit == nullptr)
                return;

            auto& edit = *opened.edit;
            expectEquals (describe (edit), before);

            for (auto p : te::getAllPlugins (edit, false))
                if (auto s = dynamic_cast<te::SamplerPlugin*> (p))
                    s->flushPendingUpdates();

            const auto length = edit.getTransport().getLoopRange();
            expectWithinAbsoluteError (length.getLength().inSeconds(), 38.4, 0.001);

            auto render = [&] (const juce::String& name, const juce::Array<te::Track*>& tracks)
            {
                auto out = dir.getChildFile (name + ".wav");
                te::Renderer::renderToFile ("Riferimento", out, edit, { 0_tp, 10_tp }, te::toBitSet (tracks), true, false, {}, false);
                return levelOf (engine, out);
            };

            juce::Array<te::Track*> all;

            for (auto t : te::getAudioTracks (edit))
            {
                all.add (t);

                if (t->getClips().isEmpty())
                    continue;       // i ritorni suonano solo con le mandate

                const auto l = render (t->getName(), { t });
                expect (l.finite && l.rms > 0.002f && l.peak < 1.0f, t->getName() + ": media " + juce::String (l.rms, 4) + ", picco " + juce::String (l.peak, 3));
            }

            const auto start = juce::Time::getMillisecondCounterHiRes();
            const auto mix = render ("mix", all);
            const auto seconds = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
            expect (mix.finite && mix.rms > 0.02f && mix.peak < 1.0f, "Mix: media " + juce::String (mix.rms, 4) + ", picco " + juce::String (mix.peak, 3));
            logMessage ("Mix: picco " + juce::String (mix.peak, 3) + ", rendering " + juce::String (10.0 / seconds, 1) + " volte il tempo reale");

            // I ritorni si sentono: senza, il suono cambia
            auto dry = all;
            dry.removeLast (2);
            expect (std::abs (render ("senza-ritorni", dry).rms - mix.rms) > 0.0005f);
        }

        dir.deleteRecursively();
    }

    //==============================================================================
    void testEndurance()
    {
        const juce::Time date (2026, 11, 22, 10, 0, 0);

        en::Sample good;
        good.reading.running = true;
        good.reading.driver = "JACK";
        good.reading.device = "system";
        good.reading.sampleRate = 48000.0;
        good.reading.bufferSize = 128;
        good.reading.driverXruns = 0;
        good.interruptions = { 3, 1, 0, 0 };       // gia' contate prima della prova
        good.memory = 200 * 1024 * 1024;
        good.playing = true;

        auto at = [good] (double seconds, double played = -1.0)
        {
            auto s = good;
            s.seconds = 1000.0 + seconds;
            s.samplesPlayed = (juce::int64) ((played < 0.0 ? seconds : played) * 48000.0);
            return s;
        };

        beginTest ("Prova di durata: superata solo se arriva in fondo senza interruzioni");
        {
            en::Test t ("Prova", 3600.0, at (0), date);
            t.update (at (1800));
            expect (t.isRunning() && ! t.reachesTarget());
            t.update (at (3600));
            expect (t.getOutcome() == en::Outcome::passed && t.reachesTarget(), t.getVerdict());
            expect (t.createReport().contains ("raggiunto"));

            // Dopo la fine non cambia
            auto late = at (3700);
            late.interruptions[0] = 50;
            t.update (late);
            expect (t.getOutcome() == en::Outcome::passed && t.getInterruptions() == 0);

            en::Test brief ("Prova", 300.0, at (0), date);
            brief.update (at (300));
            expect (brief.getOutcome() == en::Outcome::passed && ! brief.reachesTarget());

            en::Test broken ("Prova", 300.0, at (0), date);
            auto xrun = at (300);
            xrun.interruptions[0] = 4;
            broken.update (xrun);
            expect (broken.getOutcome() == en::Outcome::interruptions);
            expectEquals (broken.getInterruptions(), 1);
        }

        beginTest ("Prova di durata: audio mancante, fermata, scheda cambiata o persa");
        {
            en::Test silent ("Prova", 300.0, at (0), date);
            silent.update (at (300, 280));          // il driver non ha segnalato niente
            expect (silent.getOutcome() == en::Outcome::interruptions, silent.getVerdict());

            en::Test stopped ("Prova", 300.0, at (0), date);
            auto s = at (100);
            s.playing = false;
            stopped.update (s);
            expect (stopped.getOutcome() == en::Outcome::stopped);

            en::Test changed ("Prova", 300.0, at (0), date);
            s = at (100);
            s.reading.bufferSize = 1024;
            changed.update (s);
            expect (changed.getOutcome() == en::Outcome::deviceChanged);

            en::Test lost ("Prova", 300.0, at (0), date);
            s = at (100);
            s.reading.running = false;
            lost.update (s);
            expect (lost.getOutcome() == en::Outcome::deviceStopped);

            expectEquals (en::formatDuration (3725.9), juce::String ("1:02:05"));
            expectEquals (en::formatDuration (65.0), juce::String ("1:05"));
            expect (en::getMemoryInUse() > 1024 * 1024);
        }
    }
};

ReferenceTests referenceTests;

} // namespace
