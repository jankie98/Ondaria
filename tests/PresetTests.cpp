/*
    Sonora - test dei preset dei device.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "devices/GuitarDevices.h"
#include "session/Presets.h"
#include "session/Racks.h"
#include "session/Session.h"
#include "session/Tasks.h"

namespace te = tracktion;

namespace
{

struct PresetTests final : public juce::UnitTest
{
    PresetTests() : UnitTest ("Preset", "Sonora") {}

    void runTest() override
    {
        namespace presets = sonora::presets;
        namespace devices = sonora::devices;

        te::Engine engine ("SonoraPresetTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);
        devices::registerAll (engine);

        const auto root = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Preset");
        root.deleteRecursively();

        auto edit = te::createEmptyEdit (engine, juce::File::createTempFile (".tracktionedit"));
        edit->ensureNumberOfAudioTracks (1);
        auto& track = *te::getAudioTracks (*edit)[0];
        auto& undo = edit->getUndoManager();

        auto insert = [&] (const char* type)
        {
            auto p = edit->getPluginCache().createNewPlugin (type, {});
            track.pluginList.insertPlugin (p, 0, nullptr);
            return p;
        };

        auto gatePlugin = insert (devices::NoiseGateDevice::xmlTypeName);
        auto otherGate = insert (devices::NoiseGateDevice::xmlTypeName);
        auto gainPlugin = insert (devices::GainDevice::xmlTypeName);
        auto reverb = insert (te::ReverbPlugin::xmlTypeName);

        auto param = [] (te::Plugin::Ptr p, const char* id) { return p->getAutomatableParameterByID (id); };
        auto value = [&] (te::Plugin::Ptr p, const char* id) { return param (p, id)->getCurrentExplicitValue(); };
        auto set = [&] (te::Plugin::Ptr p, const char* id, float v) { param (p, id)->setParameter (v, juce::sendNotification); };

        const float defaultHold = value (gatePlugin, "hold");

        beginTest ("Salvare e richiamare su un altro device dello stesso tipo");
        {
            expect (presets::canHavePresets (*gatePlugin) && presets::canHavePresets (*reverb));
            expect (presets::getPresets (*gatePlugin).empty());

            set (gatePlugin, "threshold", -37.5f);
            set (gatePlugin, "hold", 123.0f);
            auto r = presets::save (*gatePlugin, "Ritmica stretta");
            expect (r.wasOk(), r.getErrorMessage());

            auto list = presets::getPresets (*otherGate);
            expectEquals ((int) list.size(), 1);

            if (list.empty())
                return;

            expectEquals (list[0].name, juce::String ("Ritmica stretta"));
            expect (presets::getPresets (*gainPlugin).empty(), "I preset di un device non compaiono negli altri");

            undo.beginNewTransaction ("Preset");
            r = presets::load (*otherGate, list[0].file);
            expect (r.wasOk(), r.getErrorMessage());
            expectWithinAbsoluteError (value (otherGate, "threshold"), -37.5f, 0.001f);
            expectWithinAbsoluteError (value (otherGate, "hold"), 123.0f, 0.01f);
        }

        beginTest ("Un solo annulla riporta tutti i parametri, ripeti li rimette");
        {
            undo.undo();
            expectWithinAbsoluteError (value (otherGate, "hold"), defaultHold, 0.01f);
            expect (std::abs (value (otherGate, "threshold") + 37.5f) > 1.0f);
            undo.redo();
            expectWithinAbsoluteError (value (otherGate, "hold"), 123.0f, 0.01f);
            expectWithinAbsoluteError (value (otherGate, "threshold"), -37.5f, 0.001f);
        }

        beginTest ("I valori caricati finiscono nel progetto salvato");
        {
            edit->flushState();
            expectWithinAbsoluteError ((float) otherGate->state["hold"], 123.0f, 0.01f);
        }

        beginTest ("Valori iniziali");
        {
            undo.beginNewTransaction ("Iniziali");
            presets::reset (*otherGate);
            expectWithinAbsoluteError (value (otherGate, "hold"), defaultHold, 0.01f);
            undo.undo();
            expectWithinAbsoluteError (value (otherGate, "hold"), 123.0f, 0.01f);
        }

        beginTest ("Nomi: caratteri vietati, vuoti, sostituzione");
        {
            expect (presets::getFileFor (*gainPlugin, "  ") == juce::File());
            expect (presets::getFileFor (*gainPlugin, "../..") == juce::File());
            expect (presets::save (*gainPlugin, "").failed());

            const auto accented = juce::String::fromUTF8 ("Pi\xc3\xb9 / forte");
            expect (presets::getFileFor (*gainPlugin, accented).getParentDirectory() == presets::getFolder (*gainPlugin));
            set (gainPlugin, "gain", 6.0f);
            expect (presets::save (*gainPlugin, accented).wasOk());
            set (gainPlugin, "gain", 9.0f);
            expect (presets::save (*gainPlugin, accented).wasOk());
            expectEquals ((int) presets::getPresets (*gainPlugin).size(), 1);
            set (gainPlugin, "gain", 0.0f);
            expect (presets::load (*gainPlugin, presets::getPresets (*gainPlugin)[0].file).wasOk());
            expectWithinAbsoluteError (value (gainPlugin, "gain"), 9.0f, 0.001f);
        }

        beginTest ("File sbagliati: messaggio e nessun cambiamento");
        {
            const auto dir = presets::getFolder (*gainPlugin);
            auto tryLoad = [&] (const juce::String& content)
            {
                auto f = dir.getChildFile ("prova.xml");
                f.replaceWithText (content);
                return presets::load (*gainPlugin, f);
            };

            expect (tryLoad ("non e' xml").failed());
            expect (tryLoad ("<ALTRO/>").failed());
            expect (tryLoad ("<ONDARIAPRESET version=\"1\" device=\"ondariaTuner\"/>").failed());
            expect (tryLoad ("<ONDARIAPRESET version=\"99\" device=\"ondariaGain\"/>").failed());
            expect (presets::load (*gainPlugin, dir.getChildFile ("manca.ondapreset")).failed());
            expectWithinAbsoluteError (value (gainPlugin, "gain"), 9.0f, 0.001f);

            // Fuori intervallo, non numerici, sconosciuti: si tiene quello che ha senso
            expect (tryLoad ("<ONDARIAPRESET version=\"1\" device=\"ondariaGain\"><PARAM id=\"gain\" value=\"9999\"/>"
                             "<PARAM id=\"boh\" value=\"1\"/><PARAM id=\"mute\" value=\"nan\"/></ONDARIAPRESET>").wasOk());
            expectEquals (value (gainPlugin, "gain"), param (gainPlugin, "gain")->valueRange.end);
            expectEquals (value (gainPlugin, "mute"), 0.0f);
        }

        beginTest ("Anche per i device del motore");
        {
            auto p = reverb->getAutomatableParameters()[0];
            p->setParameter (0.77f, juce::sendNotification);
            expect (presets::save (*reverb, "Sala").wasOk());
            p->setParameter (0.1f, juce::sendNotification);
            expect (presets::load (*reverb, presets::getPresets (*reverb)[0].file).wasOk());
            expectWithinAbsoluteError (p->getCurrentExplicitValue(), 0.77f, 0.001f);
        }

        beginTest ("In un rack, la manopola mossa da una macro resta alla macro");
        {
            const auto file = presets::getFileFor (*gatePlugin, "Ritmica stretta");
            te::Plugin::Array group;
            group.add (otherGate);
            auto instance = sonora::racks::group (track, group);
            expect (instance != nullptr);
            auto rack = instance != nullptr ? sonora::racks::getRackType (*instance) : nullptr;
            expect (rack != nullptr);

            if (rack != nullptr)
            {
                auto inside = sonora::racks::getChainPlugins (*rack, 0)[0];
                te::Plugin::Ptr insidePtr (inside);
                presets::reset (*inside);
                expect (sonora::racks::map (*rack, 0, *param (insidePtr, "hold")));
                const float mapped = value (insidePtr, "hold");
                expect (presets::load (*inside, file).wasOk());
                expectEquals (value (insidePtr, "hold"), mapped);
                expectWithinAbsoluteError (value (insidePtr, "threshold"), -37.5f, 0.001f);
            }
        }

        root.deleteRecursively();
        undo.clearUndoHistory();
        gatePlugin = nullptr;
        otherGate = nullptr;
        gainPlugin = nullptr;
        reverb = nullptr;
    }
};

PresetTests presetTests;
} // namespace
