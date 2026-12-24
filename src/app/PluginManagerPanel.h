/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Widgets.h"
#include "session/PluginInstall.h"

namespace sonora
{

/** Finestra "Gestisci plugin": la lista dei plugin, con i pulsanti per aggiungerne da un file
    o da una cartella (o trascinandoli qui) e per cercare quelli installati nel sistema.
*/
class PluginManagerPanel final : public juce::Component,
                                 public juce::FileDragAndDropTarget,
                                 private juce::Timer
{
public:
    PluginManagerPanel (juce::AudioPluginFormatManager&, juce::KnownPluginList&, const juce::File& deadMansPedal);
    ~PluginManagerPanel() override;

    /** Copia i plugin contenuti in questi file o cartelle e li analizza; chiede prima di sostituire. */
    void addFrom (const juce::Array<juce::File>&);

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override     { return job == nullptr; }
    void fileDragEnter (const juce::StringArray&, int, int) override    { setDragOver (true); }
    void fileDragExit (const juce::StringArray&) override               { setDragOver (false); }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    class List;
    class Job;

    void showAddMenu();
    void showMoreMenu();
    void choose (bool folder);
    void install (const plugininstall::Found&);
    void showReport (const plugininstall::Report&, bool searching);
    void setStatus (const juce::String&, juce::Colour);
    void setDragOver (bool);
    void run (std::function<void (Job&)> work, std::function<void (Job&)> finished);
    void timerCallback() override;

    juce::AudioPluginFormatManager& formats;
    juce::KnownPluginList& known;

    std::unique_ptr<List> list;
    FlatButton addButton { "Aggiungi plugin...", 12.5f }, searchButton { "Cerca plugin installati", 12.5f },
               moreButton { "Altro...", 12.5f }, cancelButton { "Annulla", 12.5f };
    juce::TextEditor status;
    double progress = 0;
    juce::ProgressBar progressBar { progress };
    bool dragOver = false;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1) };
    std::unique_ptr<Job> job;
};

} // namespace sonora
