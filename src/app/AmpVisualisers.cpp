/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "DeviceVisualiser.h"
#include "Surface.h"
#include "Theme.h"
#include "devices/AmpDevices.h"
#include "devices/NamDevice.h"
#include "session/GuitarRig.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    /** Curva di risposta in frequenza, da 40 Hz a 12 kHz. */
    void drawResponse (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour tint, float minDb, float maxDb,
                       const std::function<double (double)>& dbAt)
    {
        constexpr double lowest = 40.0, highest = 12000.0;
        const auto xFor = [&] (double hz) { return r.getX() + r.getWidth() * (float) (std::log (hz / lowest) / std::log (highest / lowest)); };
        const auto yFor = [&] (double db) { return juce::jmap (juce::jlimit (minDb, maxDb, (float) db), minDb, maxDb, r.getBottom(), r.getY()); };

        g.setFont (fonts::mono (10.5f));

        for (double hz : { 100.0, 1000.0, 5000.0 })
        {
            g.setColour (display::grid());
            g.fillRect (xFor (hz), r.getY(), 1.0f, r.getHeight());
            g.setColour (display::dim());
            g.drawText (hz < 1000.0 ? juce::String ((int) hz) : juce::String ((int) hz / 1000) + "k",
                        juce::Rectangle<float> (xFor (hz) + 3.0f, r.getBottom() - 12.0f, 30.0f, 12.0f), juce::Justification::centredLeft);
        }

        g.setColour (display::grid());
        g.fillRect (r.getX(), yFor (0.0), r.getWidth(), 1.0f);

        surface::curve (g, r, tint, [&] (float x)
        {
            return (juce::jlimit (minDb, maxDb, (float) dbAt (lowest * std::pow (highest / lowest, (double) x))) - minDb) / (maxDb - minDb);
        });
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
/** Overdrive: la quantita' di drive e una valvola che si scalda con quello che suoni. */
class OverdriveVisualiser final : public DeviceVisualiser
{
public:
    OverdriveVisualiser (devices::OverdriveDevice& d, juce::Colour c) : DeviceVisualiser (c), device (d)
    {
        setTooltip ("La valvola si scalda quanto il suono viene distorto davvero: con il drive e con la forza con cui suoni");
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
        const auto r = plotArea().reduced (4.0f);
        const float drive = device.drive.getCurrentValue();
        const float amount = device.drive.getCurrentNormalisedValue();

        // Quanto la curva si allontana da una retta al livello che arriva: zero = suono intatto
        const float in = juce::jmax (0.02f, level);
        const float straight = dsp::Overdrive::curve (0.002f, drive) / 0.002f * in;
        const float bent = level > 0.0f ? juce::jlimit (0.0f, 1.0f, 1.0f - dsp::Overdrive::curve (in, drive) / juce::jmax (0.0001f, straight)) : 0.0f;
        const float heat = juce::jlimit (0.0f, 1.0f, 0.18f + 0.22f * amount + 0.6f * bent);

        if (compact)
            return paintWave (g, plotArea(), drive, bent);

        auto tube = r.withLeft (r.getRight() - 64.0f).withSizeKeepingCentre (38.0f, juce::jmin (78.0f, r.getHeight()));
        const auto warm = juce::Colour (0xffff9d2e);
        const float glow = tube.getHeight() * 0.95f;
        g.setGradientFill ({ warm.withAlpha (0.55f * heat), tube.getCentre(), warm.withAlpha (0.0f), tube.getCentre().translated (glow, 0.0f), true });
        g.fillRect (getLocalBounds().reduced (2));

        juce::Path glass;
        glass.addRoundedRectangle (tube.getX(), tube.getY(), tube.getWidth(), tube.getHeight(), 15.0f, 15.0f, true, true, false, false);
        g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.withAlpha (0.16f), tube.getY(), juce::Colours::white.withAlpha (0.04f), tube.getBottom()));
        g.fillPath (glass);
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.strokePath (glass, juce::PathStrokeType (1.0f));

        const auto filament = tube.reduced (13.0f, 13.0f);
        g.setGradientFill (juce::ColourGradient::vertical (warm.interpolatedWith (juce::Colours::white, 0.75f * heat).withAlpha (0.25f + 0.75f * heat), filament.getY(),
                                                          warm.withAlpha (0.2f + 0.8f * heat), filament.getBottom()));
        g.fillRoundedRectangle (filament, 6.0f);

        auto text = r.withRight (tube.getX() - 8.0f).withSizeKeepingCentre (tube.getX() - 8.0f - r.getX(), 46.0f);
        g.setColour (display::dim());
        g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
        g.drawText ("Drive", text.removeFromTop (16.0f), juce::Justification::centredLeft);
        dots::text (g, juce::String (juce::roundToInt (amount * 100.0f)) + "%", text, 3.6f, warm, juce::Justification::centredLeft);
    }

private:
    /** Un'onda che passa per la curva vera: piu' drive, piu' si squadra. */
    void paintWave (juce::Graphics& g, juce::Rectangle<float> r, float drive, float bent) const
    {
        g.setColour (display::grid());
        g.fillRect (r.getX(), r.getCentreY(), r.getWidth(), 1.0f);
        const float top = juce::jmax (0.0001f, dsp::Overdrive::curve (0.5f, drive));

        surface::curve (g, r, tint.interpolatedWith (theme::lit (colours::record), 0.6f * bent), [&] (float x)
        {
            return 0.5f + 0.44f * dsp::Overdrive::curve (0.5f * std::sin (x * 3.0f * juce::MathConstants<float>::twoPi), drive) / top;
        }, 0.5f);
    }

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
        drawResponse (g, plotArea(), tint, -18.0f, 18.0f, [&s] (double hz) { return dsp::GuitarAmp::toneDb (s, hz); });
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
        g.setColour (device.hasModel() ? colour : display::dim());
        g.setFont (fonts::ui (15.0f, fonts::Weight::semibold));
        g.drawFittedText (device.hasModel() ? device.getModelName() : juce::String ("Nessun modello"), r.toNearestInt(), juce::Justification::centred, 2, 0.7f);
        g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
        g.setColour (problem.isNotEmpty() ? display::warning() : isMouseOver() ? display::text() : display::dim());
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
            drawResponse (g, r, tint, -36.0f, 12.0f, [this] (double hz) { return juce::Decibels::gainToDecibels (device.getMagnitude (hz)); });

        g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
        g.setColour (isMouseOver() ? display::text() : missing ? display::warning() : display::dim());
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

        dots::Grid grid (g, r, display::pitch);
        const int middle = grid.rows / 2;

        const auto bar = [&] (float ms, float height, bool up, bool down, juce::Colour c)
        {
            const int column = juce::roundToInt (ms / seconds * (float) (grid.columns - 2)), lit = juce::roundToInt (height * (float) middle);
            grid.add (column, up ? middle - lit : middle, 2, (up ? lit : 0) + (down ? lit : 0) + 1);
            grid.fill (c);
        };

        bar (0.0f, 1.0f, true, true, display::dim());

        for (int i = 1; i <= 60 && time * (float) i < seconds && level > 0.01f; ++i)
        {
            const bool bounce = device.pingPong.isOn();
            bar (time * (float) i, level, ! bounce || i % 2 == 1, ! bounce || i % 2 == 0,
                 colour.withAlpha (juce::jlimit (0.25f, 1.0f, 0.3f + level)));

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
