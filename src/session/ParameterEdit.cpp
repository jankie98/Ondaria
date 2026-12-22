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
    /** Cerca il parametro per identificativo: il device puo' essere stato ricreato nel frattempo. */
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
            if (auto plugin = edit.getPluginCache().getPluginFor (ownerID))
                if (auto p = plugin->getAutomatableParameterByID (paramID); p != nullptr && ! juce::exactlyEqual (p->getCurrentExplicitValue(), value))
                    p->setParameter (value, juce::sendNotification);

            return true;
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

    if (auto plugin = p.getPlugin(); plugin != nullptr && ! juce::exactlyEqual (now, before))
        p.getEdit().getUndoManager().perform (new ParameterChange (p.getEdit(), plugin->itemID, p.paramID, before, now));
}

} // namespace sonora::parameters
