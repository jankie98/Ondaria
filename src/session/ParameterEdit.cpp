/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "ParameterEdit.h"

namespace te = tracktion;

namespace sonora::parameters
{

namespace
{
    /** Cerca il parametro per identificativo: il device puo' essere stato ricreato nel frattempo.
        Una macro non sta in un device: owner non e' valido e basta il suo identificativo. */
    class ParameterChange final : public juce::UndoableAction
    {
    public:
        ParameterChange (te::Edit& e, te::EditItemID owner, const juce::String& id, float from, float to)
            : edit (e), ownerID (owner), paramID (id), before (from), after (to)
        {
        }

        bool perform() override     { return apply (after); }
        bool undo() override        { return apply (before); }
        int getSizeInUnits() override { return (int) sizeof (*this); }

        juce::UndoableAction* createCoalescedAction (juce::UndoableAction* next) override
        {
            if (auto n = dynamic_cast<ParameterChange*> (next); n != nullptr && n->ownerID == ownerID && n->paramID == paramID)
                return new ParameterChange (edit, ownerID, paramID, before, n->after);

            return nullptr;
        }

    private:
        bool apply (float value)
        {
            // Se il device non c'e' si prosegue: rispondere false svuoterebbe tutta la storia
            if (auto p = find(); p != nullptr && ! juce::exactlyEqual (p->getCurrentExplicitValue(), value))
                p->setParameter (value, juce::sendNotification);

            return true;
        }

        te::AutomatableParameter::Ptr find() const
        {
            if (! ownerID.isValid())
                return te::getMacroParameterForID (edit, te::EditItemID::fromString (paramID)).get();

            if (auto plugin = edit.getPluginCache().getPluginFor (ownerID))
                return plugin->getAutomatableParameterByID (paramID);

            return {};
        }

        te::Edit& edit;   // la storia di annulla vive dentro il progetto
        te::EditItemID ownerID;
        juce::String paramID;
        float before, after;
    };
}

void recordChange (te::AutomatableParameter& p, float before)
{
    const float now = p.getCurrentExplicitValue();
    const auto plugin = p.getPlugin();

    if (juce::exactlyEqual (now, before) || (plugin == nullptr && dynamic_cast<te::MacroParameter*> (&p) == nullptr))
        return;

    p.getEdit().getUndoManager().perform (new ParameterChange (p.getEdit(), plugin != nullptr ? plugin->itemID : te::EditItemID(), p.paramID, before, now));
}

} // namespace sonora::parameters
