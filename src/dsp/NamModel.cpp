/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "NamModel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

#include "NAM/get_dsp.h"

// Il ricampionatore viene da iPlug2, e si aspetta di trovarne queste due costanti
namespace iplug { constexpr double PI = 3.14159265358979323846; }
namespace dsp { constexpr int DEFAULT_BLOCK_SIZE = 1024; }

#include "dsp/ResamplingContainer/ResamplingContainer.h"

namespace sonora::dsp
{

namespace
{
    using Json = nlohmann::json;
    using Resampler = ::dsp::ResamplingContainer<float, 1, 12>;

    // Le tabelle del ricampionatore e delle attivazioni sono comuni a tutti i modelli, e si
    // riempiono la prima volta che servono: due caricamenti insieme si pesterebbero i piedi
    std::mutex sharedTables;

    std::string textOf (const Json& metadata, const char* key)
    {
        const auto it = metadata.find (key);
        return it != metadata.end() && it->is_string() ? it->get<std::string>() : std::string();
    }

    NamInfo infoOf (const Json& file)
    {
        NamInfo info;
        const auto it = file.find ("metadata");

        if (it == file.end() || ! it->is_object())
            return info;

        info.name = textOf (*it, "name");
        info.author = textOf (*it, "modeled_by");
        info.make = textOf (*it, "gear_make");
        info.model = textOf (*it, "gear_model");
        info.gear = textOf (*it, "gear_type");
        info.tone = textOf (*it, "tone_type");

        if (const auto l = it->find ("loudness"); l != it->end() && l->is_number() && std::isfinite (l->get<double>()))
            info.loudness = l->get<double>();

        return info;
    }

    bool looksLikeModel (const Json& file)
    {
        return file.is_object() && file.contains ("version") && file.contains ("architecture");
    }
}

struct NamModel::Engine
{
    std::unique_ptr<nam::DSP> model;
    std::unique_ptr<Resampler> resampler;       // solo se le frequenze sono diverse
    std::vector<float> output;
    int maxBlock = 0, latency = 0;

    double getRate() const
    {
        const double rate = model->GetExpectedSampleRate();
        return rate > 0.0 ? rate : 48000.0;     // i file piu' vecchi non lo dicono, ed erano a 48 kHz
    }

    /** Il ritardo vero di andata e ritorno: quello che dice il ricampionatore e' di due o tre
        campioni piu' corto. Una rampa in ritardo e' la stessa rampa, piu' bassa. */
    static int measureLatency (double sampleRate, double modelRate)
    {
        constexpr int num = 1024;
        Resampler r (modelRate);
        r.Reset (sampleRate, num);
        std::vector<float> in (num), out (num);

        for (int i = 0; i < num; ++i)
            in[(size_t) i] = (float) i;

        float *i = in.data(), *o = out.data();
        r.ProcessBlock (&i, &o, num, [] (float** a, float** b, int n) { std::copy_n (a[0], n, b[0]); });
        return std::max (0, (int) std::lround (in[num - 100] - out[num - 100]));
    }

    void run (float** in, float** out, int num)     { model->process (in, out, num); }
};

NamModel::NamModel (std::unique_ptr<Engine> e) : engine (std::move (e)) {}
NamModel::~NamModel() = default;

std::optional<NamInfo> NamModel::readInfo (const void* data, size_t size)
{
    // I pesi sono quasi tutto il file: si saltano senza tenerli
    const auto skipWeights = [] (int, Json::parse_event_t event, Json& value)
    {
        return event != Json::parse_event_t::key || (value != "weights" && value != "config");
    };

    const auto text = static_cast<const char*> (data);
    const auto file = Json::parse (text, text + size, skipWeights, false);

    if (! looksLikeModel (file))
        return {};

    return infoOf (file);
}

std::unique_ptr<NamModel> NamModel::load (const void* data, size_t size, std::string& error)
{
    try
    {
        const auto text = static_cast<const char*> (data);
        const auto file = Json::parse (text, text + size, nullptr, false);

        if (! looksLikeModel (file))
        {
            error = "non \xc3\xa8 un modello NAM";
            return {};
        }

        auto e = std::make_unique<Engine>();

        {
            const std::scoped_lock lock (sharedTables);
            nam::activations::Activation::enable_fast_tanh();       // come il plugin ufficiale
            e->model = nam::get_dsp (file, { .prewarm = false });
        }

        if (e->model == nullptr || e->model->NumInputChannels() != 1 || e->model->NumOutputChannels() != 1)
        {
            error = "ha pi\xc3\xb9 di un canale";
            return {};
        }

        const double rate = e->getRate();

        if (rate < 8000.0 || rate > 384000.0 || rate != std::floor (rate))
        {
            error = "ha una frequenza di campionamento non valida";
            return {};
        }

        std::unique_ptr<NamModel> model (new NamModel (std::move (e)));
        model->info = infoOf (file);
        return model;
    }
    catch (const std::exception& e)
    {
        error = e.what();
        return {};
    }
}

double NamModel::getModelRate() const       { return engine->getRate(); }

void NamModel::prepare (double sampleRate, int maxBlockSize)
{
    const double modelRate = engine->getRate();
    engine->maxBlock = std::max (1, maxBlockSize);
    engine->output.assign ((size_t) engine->maxBlock, 0.0f);

    if (std::abs (sampleRate - modelRate) < 0.5)
    {
        engine->resampler.reset();
        engine->latency = 0;
        engine->model->Reset (modelRate, engine->maxBlock);
        return;
    }

    engine->model->Reset (modelRate, (int) std::ceil (engine->maxBlock * modelRate / sampleRate) + 1);

    const std::scoped_lock lock (sharedTables);
    engine->resampler = std::make_unique<Resampler> (modelRate);
    engine->resampler->Reset (sampleRate, engine->maxBlock);
    engine->latency = Engine::measureLatency (sampleRate, modelRate);
}

int NamModel::getLatencySamples() const
{
    return engine->latency;
}

void NamModel::process (float* samples, int numSamples)
{
    for (int done = 0; done < numSamples;)
    {
        const int num = std::min (engine->maxBlock, numSamples - done);
        float* in = samples + done;
        float* out = engine->output.data();

        // La lambda tiene un solo puntatore: std::function non alloca
        if (engine->resampler != nullptr)
            engine->resampler->ProcessBlock (&in, &out, num, [e = engine.get()] (float** i, float** o, int n) { e->run (i, o, n); });
        else
            engine->run (&in, &out, num);

        std::memcpy (in, out, (size_t) num * sizeof (float));
        done += num;
    }
}

} // namespace sonora::dsp
