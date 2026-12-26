/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "TabletPanel.h"
#include "Animation.h"
#include "Surface.h"

#include "../../external/qrcodegen/qrcodegen.hpp"

namespace sonora
{

namespace
{
    constexpr int panelWidth = 760, panelHeight = 440, headerHeight = 66, codeSide = 272, gap = 28;

    juce::String ms (double v)      { return juce::String (v, v < 10.0 ? 1 : 0) + " ms"; }
}

TabletPanel::TabletPanel (tablet::Server& s) : server (s)
{
    setWantsKeyboardFocus (true);

    for (auto* b : { &copyButton, &offButton })
    {
        b->setBaseColour (colours::panelLight);
        addAndMakeVisible (b);
    }

    closeButton.setIconColour (colours::textMid);
    closeButton.onClick = [this] { dismiss(); };
    addAndMakeVisible (closeButton);

    copyButton.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (server.getUrl (chosen));

        if (onStatus)
            onStatus ("Indirizzo per il tablet copiato: aprilo solo sui tuoi dispositivi, contiene la chiave");
    };

    offButton.onClick = [this]
    {
        server.stop();
        dismiss();

        if (onStatus)
            onStatus ("Collegamento con il tablet spento");
    };
}

void TabletPanel::show()
{
    chosen = {};
    setAddresses (tablet::findAddresses());
    startTimer (1000);
    anim::fadeIn (*this, 120);
    toFront (true);
    grabKeyboardFocus();
}

void TabletPanel::dismiss()
{
    stopTimer();
    setVisible (false);
}

void TabletPanel::timerCallback()
{
    // Il cavo compare quando sul tablet si accende il tethering
    if (auto now = tablet::findAddresses(); now != addresses)
        setAddresses (std::move (now));

    repaint();
}

void TabletPanel::setAddresses (std::vector<tablet::Address> found)
{
    // Un cavo appena collegato si propone da solo
    const auto hasCable = [] (auto& list) { return ! list.empty() && list.front().kind == tablet::Address::Kind::usb; };
    const bool cableIsNew = hasCable (found) && ! hasCable (addresses);
    addresses = std::move (found);
    addressButtons.clear();

    for (auto& a : addresses)
    {
        auto* b = addressButtons.add (new FlatButton (tablet::describe (a.kind) + "  " + a.ip, 12.5f));
        b->setBaseColour (colours::panelLight);
        b->setOnColours (colours::accent, colours::ink);
        b->onClick = [this, ip = a.ip] { choose (ip); };
        addAndMakeVisible (b);
    }

    const bool stillThere = std::any_of (addresses.begin(), addresses.end(), [this] (auto& a) { return a.ip == chosen; });
    choose (addresses.empty() ? juce::String() : stillThere && ! cableIsNew ? chosen : addresses.front().ip);
    resized();
}

void TabletPanel::choose (const juce::String& ip)
{
    chosen = ip;
    code.clear();
    codeSize = 0;
    copyButton.setEnabled (ip.isNotEmpty());

    for (size_t i = 0; i < addresses.size(); ++i)
        addressButtons[(int) i]->setToggleState (addresses[i].ip == ip, juce::dontSendNotification);

    if (ip.isNotEmpty())
    {
        const auto qr = qrcodegen::QrCode::encodeText (server.getUrl (ip).toRawUTF8(), qrcodegen::QrCode::Ecc::MEDIUM);
        codeSize = qr.getSize();

        for (int y = 0; y < codeSize; ++y)
            for (int x = 0; x < codeSize; ++x)
                if (qr.getModule (x, y))
                    code.addRectangle (x, y, 1, 1);
    }

    repaint();
}

//==============================================================================
juce::Rectangle<int> TabletPanel::panelArea() const
{
    const auto r = getLocalBounds();
    const int w = juce::jmin (panelWidth, r.getWidth() - 32), h = juce::jmin (panelHeight, r.getHeight() - 32);
    return { r.getCentreX() - w / 2, juce::jmax (16, (r.getHeight() - h) / 3), w, h };
}

juce::Rectangle<int> TabletPanel::codeArea() const
{
    return panelArea().reduced (24, 0).withTrimmedTop (headerHeight).removeFromTop (codeSide).removeFromLeft (codeSide);
}

void TabletPanel::resized()
{
    closeButton.setBounds (panelArea().removeFromTop (headerHeight).removeFromRight (56).withSizeKeepingCentre (28, 28));

    auto r = panelArea().reduced (24, 0).withTrimmedTop (headerHeight);
    auto footer = r.removeFromBottom (54).withTrimmedBottom (22);
    offButton.setBounds (footer.removeFromRight (180));
    footer.removeFromRight (8);
    copyButton.setBounds (footer.removeFromRight (140));

    auto right = r.withTrimmedLeft (codeSide + gap).withTrimmedTop (24);

    // Al massimo tre: tutte le altre reti di un PC sono rarita'
    for (int i = 0; i < addressButtons.size(); ++i)
    {
        addressButtons[i]->setVisible (i < 3);
        addressButtons[i]->setBounds (right.removeFromTop (32));
        right.removeFromTop (6);
    }
}

void TabletPanel::paint (juce::Graphics& g)
{
    surface::veil (g);

    const auto area = panelArea();
    surface::sheet (g, area.toFloat());

    auto header = area.reduced (24, 0).removeFromTop (headerHeight);
    g.setColour (colours::text);
    g.setFont (fonts::ui (16.0f, fonts::Weight::semibold));
    g.drawText ("Collega un tablet", header, juce::Justification::centredLeft);

    const auto square = codeArea().toFloat();

    if (codeSize > 0)
    {
        // Sempre scuro su chiaro, in tutti e due i temi: cosi' le fotocamere lo leggono
        g.setColour (juce::Colours::white);
        g.fillRoundedRectangle (square, 12.0f);

        const float unit = std::floor (square.getWidth() / (float) (codeSize + 8)), side = unit * (float) codeSize;
        g.setColour (juce::Colours::black);
        g.fillPath (code, juce::AffineTransform::scale (unit).translated (std::round (square.getCentreX() - side / 2), std::round (square.getCentreY() - side / 2)));
    }

    const auto text = [&g] (const juce::String& s, juce::Rectangle<int> where, juce::Colour c, float size = 12.5f, bool strong = false)
    {
        g.setColour (c);
        g.setFont (fonts::ui (size, strong ? fonts::Weight::semibold : fonts::Weight::regular));
        g.drawFittedText (s, where, juce::Justification::topLeft, juce::jmax (1, where.getHeight() / 15), 1.0f);
    };

    if (codeSize == 0)
    {
        surface::well (g, square, 12.0f);
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (13.0f));
        g.drawFittedText ("Questo computer non ha una rete: collega il Wi-Fi o il cavo", square.toNearestInt().reduced (30), juce::Justification::centred, 3, 1.0f);
    }

    text ("Inquadra il codice con la fotocamera del tablet: si apre Ondaria, senza installare niente.",
          { (int) square.getX(), (int) square.getBottom() + 10, codeSide, 34 }, colours::textMid);

    auto right = area.reduced (24, 0).withTrimmedTop (headerHeight).withTrimmedLeft (codeSide + gap).withTrimmedBottom (54);
    text ("Rete", right.removeFromTop (24), colours::textDim, 12.0f);
    right.removeFromTop (juce::jmin (3, addressButtons.size()) * 38 + 12);

    const int num = server.getNumTablets();
    auto line = right.removeFromTop (22);
    surface::led (g, line.removeFromLeft (16).toFloat().withTrimmedBottom (4.0f).getCentre(), 7.0f, colours::play, num > 0);
    text (num == 0 ? "Nessun tablet collegato" : num == 1 ? "Tablet collegato" : juce::String (num) + " tablet collegati", line, colours::text, 13.5f, true);
    right.removeFromTop (6);

    using Kind = tablet::Address::Kind;
    bool measured = false;

    for (auto kind : { Kind::usb, Kind::wifi, Kind::other })
        if (const auto m = server.getMeasurement (kind))
        {
            measured = true;
            auto row = right.removeFromTop (22);
            text (tablet::describe (kind), row.removeFromLeft (90), colours::textMid);
            text ("di solito " + ms (m->usual) + ", al peggio " + ms (m->worst), row, colours::text);
        }

    if (! measured)
        text ("Sul tablet premi \"Misura il ritardo\": l'esito compare anche qui.", right.removeFromTop (36), colours::textMid);

    right.removeFromTop (12);

    if (std::none_of (addresses.begin(), addresses.end(), [] (auto& a) { return a.kind == Kind::usb; }))
        text (juce::String::fromUTF8 ("Per suonare \xc3\xa8 meglio il cavo USB. Collegalo, poi sul tablet cerca \"tethering USB\" nelle impostazioni e accendilo: qui compare la rete del cavo."),
              right.removeFromTop (64), colours::textMid);
}

void TabletPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! panelArea().contains (e.getPosition()))
        dismiss();
}

bool TabletPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
        dismiss();

    return true;   // il pannello e' modale: i tasti non passano sotto
}

} // namespace sonora
