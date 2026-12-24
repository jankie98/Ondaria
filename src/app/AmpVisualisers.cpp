/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "DeviceVisualiser.h"
#include "Theme.h"
#include "devices/AmpDevices.h"
#include "devices/NamDevice.h"
#include "session/GuitarRig.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    void drawFilled (juce::Graphics& g, const juce::Path& curve, juce::Rectangle<float> r, juce::Colour colour)
    {
        auto area = curve;
        area.lineTo (r.getBottomRight());
        area.lineTo (r.getBottomLeft());
        area.closeSubPath();
        g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.28f), 0.0f, r.getY(), colour.withAlpha (0.03f), 0.0f, r.getBottom(), false));
        g.fillPath (area);
        g.setColour (colour);
        g.strokePath (curve, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    /** Curva di risposta in frequenza, da 40 Hz a 12 kHz. */
    void drawResponse (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, float minDb, float maxDb,
                       const std::function<double (double)>& dbAt)
    {
        constexpr double lowest = 40.0, highest = 12000.0;
        const auto xFor = [&] (double hz) { return r.getX() + r.getWidth() * (float) (std::log (hz / lowest) / std::log (highest / lowest)); };
        const auto yFor = [&] (double db) { return juce::jmap (juce::jlimit (minDb, maxDb, (float) db), minDb, maxDb, r.getBottom(), r.getY()); };

        g.setFont (fonts::mono (10.5f));

        for (double hz : { 100.0, 1000.0, 5000.0 })
        {
            g.setColour (colours::divider.brighter (0.15f));
            g.fillRect (xFor (hz), r.getY(), 1.0f, r.getHeight());
            g.setColour (colours::textDim);
            g.drawText (hz < 1000.0 ? juce::String ((int) hz) : juce::String ((int) hz / 1000) + "k",
                        juce::Rectangle<float> (xFor (hz) + 3.0f, r.getBottom() - 12.0f, 30.0f, 12.0f), juce::Justification::centredLeft);
        }

        g.setColour (colours::outline);
        g.fillRect (r.getX(), yFor (0.0), r.getWidth(), 1.0f);

        juce::Path curve;

        for (float x = 0.0f; x <= r.getWidth(); x += 2.0f)
        {
            const float y = yFor (dbAt (lowest * std::pow (highest / lowest, x / r.getWidth())));
            x > 0.0f ? curve.lineTo (r.getX() + x, y) : curve.startNewSubPath (r.getX(), y);
        }

        drawFilled (g, curve, r, colour);
    }

    /** Ridisegna solo quando un parametro cambia. */
    class ParameterWatch
    {
    public:
        bool changed (const te::Plugin& p)
        {
            std::vector<float> now;

            for (auto param : p.getAutomatableParameters())
                now.push_back (param->getCurrentValue());

            if (now == last)
                return false;

            last = std::move (now);
            return true;
        }

    private:
        std::vector<float> last;
    };
}

//==============================================================================
/** Overdrive: quanto si schiaccia l'onda, e fin dove arriva quello che suoni. */
class OverdriveVisualiser final : public DeviceVisualiser
{
public:
    OverdriveVisualiser (devices::OverdriveDevice& d, juce::Colour c) : DeviceVisualiser (c), device (d)
    {
        setTooltip ("Come si piega il suono: il punto segue quello che suoni");
    }

    void refresh() override
    {
        const float peak = juce::jmax (device.inputPeak.take(), level * 0.85f);
        const bool moved = std::abs (peak - level) > 0.0005f;
        level = peak < 0.0005f ? 0.0f : peak;

        if (watch.changed (device) || moved)
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        paintBackground (g);
        auto r = plotArea().reduced (2.0f);
        const float drive = device.drive.getCurrentValue();
        const float top = juce::jmax (0.01f, dsp::Overdrive::curve (range, drive));
        const auto point = [&] (float in)
        {
            const float out = dsp::Overdrive::curve (std::abs (in), drive) * (in < 0.0f ? -1.0f : 1.0f);
            return juce::Point<float> (r.getCentreX() + in / range * r.getWidth() * 0.5f, r.getCentreY() - out / top * r.getHeight() * 0.48f);
        };

        g.setColour (colours::outline);
        g.fillRect (r.getX(), r.getCentreY(), r.getWidth(), 1.0f);
        g.fillRect (r.getCentreX(), r.getY(), 1.0f, r.getHeight());

        juce::Path curve;
        curve.startNewSubPath (point (-range));

        for (float in = -range; in <= range; in += range / 60.0f)
            curve.lineTo (point (in));

        g.setColour (colour);
        g.strokePath (curve, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (level > 0.0f)
        {
            g.setColour (colours::text);

            for (float side : { -1.0f, 1.0f })
                g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (point (side * juce::jmin (level, range))));
        }
    }

private:
    static constexpr float range = 0.5f;
    devices::OverdriveDevice& device;
    ParameterWatch watch;
    float level = 0.0f;
};

//==============================================================================
class AmpVisualiser final : public DeviceVisualiser
{
public:
    AmpVisualiser (devices::AmpDevice& d, juce::Colour c) : DeviceVisualiser (c), device (d)
    {
        setTooltip ("I toni dell'amplificatore. Il gain cambia quanto satura, non questa curva");
    }

    void refresh() override
    {
        if (watch.changed (device))
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        paintBackground (g);
        const auto s = device.settings();
        drawResponse (g, plotArea(), colour, -18.0f, 18.0f, [&s] (double hz) { return dsp::GuitarAmp::toneDb (s, hz); });
    }

private:
    devices::AmpDevice& device;
    ParameterWatch watch;
};

//==============================================================================
/** Modello NAM: il nome, e un clic per caricarne un altro. */
class NamVisualiser final : public DeviceVisualiser
{
public:
    NamVisualiser (devices::NamDevice& d, juce::Colour c) : DeviceVisualiser (c), device (d)
    {
        setRepaintsOnMouseActivity (true);
        setTooltip ("Clic per caricare un modello di Neural Amp Modeler (file .nam)");
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void refresh() override
    {
        if (const auto now = device.getModelName() + "|" + device.getProblem(); now != shown)
        {
            shown = now;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        paintBackground (g);
        auto r = plotArea();
        auto line = r.removeFromBottom (15.0f);
        const auto problem = error.isNotEmpty() ? error : device.getProblem();
        const auto& source = guitar::getSource (device);
        const auto about = source.isValid() ? source.tone.creator.name + ", TONE3000" : device.getAbout();
        g.setColour (device.hasModel() ? colour : colours::textDim);
        g.setFont (fonts::ui (15.0f, fonts::Weight::semibold));
        g.drawFittedText (device.hasModel() ? device.getModelName() : juce::String ("Nessun modello"), r.toNearestInt(), juce::Justification::centred, 2, 0.7f);
        g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
        g.setColour (problem.isNotEmpty() ? colours::warning : isMouseOver() ? colours::text : colours::textMid);
        g.drawText (problem.isNotEmpty() ? problem : about.isNotEmpty() && ! isMouseOver() ? about : juce::String ("Importa un .nam..."),
                    line, juce::Justification::centredLeft, true);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! getLocalBounds().contains (e.getPosition()))
            return;

        chooser = std::make_unique<juce::FileChooser> ("Importa un modello NAM", juce::File::getSpecialLocation (juce::File::userHomeDirectory), "*.nam");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer (this)] (const juce::FileChooser& c)
        {
            if (safe == nullptr || c.getResult() == juce::File())
                return;

            safe->device.edit.getUndoManager().beginNewTransaction ("Importa modello NAM");
            safe->error = safe->device.importModel (c.getResult()).getErrorMessage();
            safe->repaint();
        });
    }

private:
    devices::NamDevice& device;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String shown, error;
};

//==============================================================================
/** Cassa: la sua risposta, e il pulsante per importare un file. */
class CabinetVisualiser final : public DeviceVisualiser
{
public:
    CabinetVisualiser (devices::CabinetDevice& d, juce::Colour c) : DeviceVisualiser (c), device (d)
    {
        setRepaintsOnMouseActivity (true);
        setTooltip ("La risposta della cassa. Clic per importare un'IR (WAV, AIFF o FLAC)");
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void refresh() override
    {
        const bool moved = watch.changed (device);

        if (moved || loads != device.getLoadCount() || name != device.getImportedName())
        {
            loads = device.getLoadCount();
            name = device.getImportedName();
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        paintBackground (g);
        auto r = plotArea();
        auto line = r.removeFromBottom (15.0f);
        const bool missing = device.usesImported() && name.isEmpty();
        const auto& source = guitar::getSource (device);
        const auto credit = source.isValid() ? " di " + source.tone.creator.name + ", TONE3000" : juce::String();

        if (! missing)
            drawResponse (g, r, colour, -36.0f, 12.0f, [this] (double hz) { return juce::Decibels::gainToDecibels (device.getMagnitude (hz)); });

        g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
        g.setColour (isMouseOver() ? colours::text : missing ? colours::warning : colours::textMid);
        g.drawText (error.isNotEmpty() ? error
                     : missing ? juce::String ("Scegli un file IR: ora suona senza cassa")
                     : device.usesImported() ? name + credit : juce::String ("Importa un'IR..."),
                    line, juce::Justification::centredLeft, true);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! getLocalBounds().contains (e.getPosition()))
            return;

        chooser = std::make_unique<juce::FileChooser> ("Importa un'IR", juce::File::getSpecialLocation (juce::File::userHomeDirectory),
                                                       "*.wav;*.aif;*.aiff;*.flac");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer (this)] (const juce::FileChooser& c)
        {
            if (safe == nullptr || c.getResult() == juce::File())
                return;

            safe->device.edit.getUndoManager().beginNewTransaction ("Importa IR");
            safe->error = safe->device.importImpulse (c.getResult()).getErrorMessage();
            safe->repaint();
        });
    }

private:
    devices::CabinetDevice& device;
    std::unique_ptr<juce::FileChooser> chooser;
    ParameterWatch watch;
    juce::String name, error;
    int loads = -1;
};

//==============================================================================
/** Delay stereo: le ripetizioni nel tempo, sopra il lato sinistro e sotto il destro. */
class EchoVisualiser final : public DeviceVisualiser
{
public:
    EchoVisualiser (devices::EchoDevice& d, juce::Colour c) : DeviceVisualiser (c), device (d) {}

    void refresh() override
    {
        if (watch.changed (device))
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        paintBackground (g);
        auto r = plotArea().reduced (2.0f);
        const float time = device.time.getCurrentValue(), feedback = device.feedback.getCurrentValue() / 100.0f;
        const float seconds = juce::jmax (2000.0f, time * 3.0f);
        float level = device.mix.getCurrentValue() / 100.0f;

        const auto bar = [&] (float ms, float height, bool up, bool down)
        {
            const float x = r.getX() + 2.0f + ms / seconds * (r.getWidth() - 6.0f), h = height * r.getHeight() * 0.46f;
            g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (x, up ? r.getCentreY() - h : r.getCentreY(),
                                                                                x + 3.0f, down ? r.getCentreY() + h : r.getCentreY()), 1.5f);
        };

        g.setColour (colours::outline);
        g.fillRect (r.getX(), r.getCentreY(), r.getWidth(), 1.0f);
        g.setColour (colours::textMid);
        bar (0.0f, 1.0f, true, true);

        for (int i = 1; i <= 60 && time * (float) i < seconds && level > 0.01f; ++i)
        {
            const bool bounce = device.pingPong.isOn();
            g.setColour (colour.withAlpha (juce::jlimit (0.25f, 1.0f, 0.3f + level)));
            bar (time * (float) i, level, ! bounce || i % 2 == 1, ! bounce || i % 2 == 0);

            // Col rimbalzo la ripetizione si abbassa solo tornando a sinistra
            if (! bounce || i % 2 == 0)
                level *= feedback;
        }
    }

private:
    devices::EchoDevice& device;
    ParameterWatch watch;
};

//==============================================================================
std::unique_ptr<DeviceVisualiser> createAmpVisualiser (te::Plugin& p, juce::Colour c)
{
    if (auto overdrive = dynamic_cast<devices::OverdriveDevice*> (&p))
        return std::make_unique<OverdriveVisualiser> (*overdrive, c);

    if (auto amp = dynamic_cast<devices::AmpDevice*> (&p))
        return std::make_unique<AmpVisualiser> (*amp, c);

    if (auto nam = dynamic_cast<devices::NamDevice*> (&p))
        return std::make_unique<NamVisualiser> (*nam, c);

    if (auto cabinet = dynamic_cast<devices::CabinetDevice*> (&p))
        return std::make_unique<CabinetVisualiser> (*cabinet, c);

    if (auto echo = dynamic_cast<devices::EchoDevice*> (&p))
        return std::make_unique<EchoVisualiser> (*echo, c);

    return {};
}

} // namespace sonora
