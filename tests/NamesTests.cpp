/*
    Sonora - test dei nomi in italiano dei device.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/Automation.h"
#include "session/Chain.h"
#include "session/Names.h"
#include "session/Tasks.h"

namespace te = tracktion;

namespace
{

struct NamesTests final : public juce::UnitTest
{
    NamesTests() : UnitTest ("Nomi", "Sonora") {}

    void runTest() override
    {
        te::Engine engine ("SonoraNamesTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);
        auto edit = te::createEmptyEdit (engine, juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Nomi.tracktionedit"));
        edit->ensureNumberOfAudioTracks (1);
        auto& track = *te::getAudioTracks (*edit)[0];

        const char* const types[] { te::FourOscPlugin::xmlTypeName, te::EqualiserPlugin::xmlTypeName, te::CompressorPlugin::xmlTypeName,
                                    te::ReverbPlugin::xmlTypeName, te::DelayPlugin::xmlTypeName, te::LowPassPlugin::xmlTypeName };

        auto describe = [&] (bool ids)
        {
            juce::StringArray s;

            for (auto type : types)
            {
                auto p = edit->getPluginCache().createNewPlugin (type, {});
                s.add (ids ? p->getPluginType() : sonora::names::of (*p));

                for (auto param : p->getAutomatableParameters())
                    s.add (ids ? param->paramID : param->getParameterName());
            }

            return s;
        };

        beginTest ("Cambiano i nomi, non gli identificativi");
        {
            juce::LocalisedStrings::setCurrentMappings (nullptr);
            const auto idsBefore = describe (true), english = describe (false);
            sonora::names::install();
            const auto italian = describe (false);

            expect (describe (true) == idsBefore, "gli identificativi restano");
            expectEquals (italian.size(), english.size());

            // Queste si dicono uguali nelle due lingue (il filtro lo traduce sempre of()); i numeri
            // degli oscillatori non contano
            const juce::StringArray same { "Pan", "Mix", "Legato", "Filtro" };

            for (int i = 0; i < english.size(); ++i)
                expect (italian[i] != english[i] || same.contains (english[i].upToFirstOccurrenceOf (" ", false, false)),
                        "senza traduzione: " + english[i]);

            expect (italian.contains ("Compressore") && italian.contains ("Soglia") && italian.contains ("Filtro") && italian.contains ("EQ"));
        }

        beginTest ("Accenti letti male");
        {
            const auto right = juce::String::fromUTF8 ("R\xc3\xa0""fols");
            const juce::juce_wchar broken[] { 'R', 0xc3, 0xa0, 'f', 'o', 'l', 's', 0 };
            expectEquals (sonora::names::repaired (juce::String (juce::CharPointer_UTF32 (broken))), right);
            expectEquals (sonora::names::repaired (right), right, "quelli giusti non cambiano");
            expectEquals (sonora::names::repaired ("Tracktion"), juce::String ("Tracktion"));
            expectEquals (sonora::names::repaired ({}), juce::String());
        }

        beginTest ("Nelle automazioni");
        {
            sonora::chain::insert (track, edit->getPluginCache().createNewPlugin (te::CompressorPlugin::xmlTypeName, {}), {});
            sonora::chain::setSendDb (track, 1, -6.0f);
            juce::StringArray names;

            for (auto& info : sonora::automation::getParameters (track))
                names.add (info.name);

            expect (names.contains ("Compressore: Soglia"), names.joinIntoString (", "));
            expect (names.contains ("Mandata B: Livello"), names.joinIntoString (", "));
        }

        juce::LocalisedStrings::setCurrentMappings (nullptr);
    }
};

static NamesTests namesTests;

} // namespace
