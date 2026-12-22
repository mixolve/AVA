#include "AceRender.h"

#if AVA_NST_ACE
#include "ChunkPlan.h"
#include "model-store.h"
#include "pipeline-synth.h"
#include <algorithm>
#include <cmath>
#include <locale>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace nst::native
{
namespace
{
// Share of the way from noise to sound that runs without the source at distance 1.
constexpr float farthest = 0.6f;

// The source is heard from time 1 down to `release` and not after it. The library can only
// switch on a step boundary, so the steps are laid out to put a boundary exactly there.
void placeSteps(AceRequest& request, float distance, int steps)
{
    const auto release = steps > 1 ? farthest * distance : 0.0f;
    const auto heard = release > 0.0f
        ? std::clamp(static_cast<int>(std::lround(static_cast<float>(steps) * (1.0f - release))), 1, steps - 1)
        : steps;
    std::ostringstream times;
    times.imbue(std::locale::classic()); // A host may use a decimal comma.
    for (int i = 0; i < steps; ++i)
        times << (i < heard ? 1.0f - (1.0f - release) * static_cast<float>(i) / static_cast<float>(heard)
                            : release * static_cast<float>(steps - i) / static_cast<float>(steps - heard))
              << ',';
    times << 0;
    request.custom_timesteps = times.str();
    request.inference_steps = steps;
    // The half step keeps the library's truncation of steps * strength on `heard`.
    request.audio_cover_strength = heard >= steps ? 1.0f
        : (static_cast<float>(heard) + 0.5f) / static_cast<float>(steps);
}
}

std::vector<std::vector<float>> renderAceTakes(const AceTakes& settings, const std::vector<float>& source,
                                               const std::function<bool()>& cancelled,
                                               const std::function<void(float)>& progress)
{
    const auto path = [&settings](const char* name)
    { return settings.weights.getChildFile(name).getFullPathName().toStdString(); };
    const auto dit = path(aceModelFiles[0]), text = path(aceModelFiles[1]), vae = path(aceModelFiles[2]);

    AceSynthParams params;
    ace_synth_default_params(&params);
    params.dit_path = dit.c_str();
    params.text_encoder_path = text.c_str();
    params.vae_path = vae.c_str();

    // One model in memory at a time.
    const std::unique_ptr<ModelStore, void (*)(ModelStore*)> store(store_create(EVICT_STRICT), store_free);
    const std::unique_ptr<AceSynth, void (*)(AceSynth*)> synth(ace_synth_load(store.get(), &params), ace_synth_free);
    if (!synth) throw std::runtime_error("Cannot load ACE-Step weights");

    auto poll = [](void* data) { return (*static_cast<const std::function<bool()>*>(data))(); };
    auto* pollData = const_cast<void*>(static_cast<const void*>(&cancelled));

    const auto chunks = planChunks(static_cast<int>(source.size()), std::max(1, settings.chunks));
    const auto parts = static_cast<float>(settings.seeds.size() * chunks.size());
    int done = 0;

    std::vector<std::vector<float>> takes;
    for (const auto seed : settings.seeds)
    {
        std::vector<float> take(source.size(), 0.0f);
        for (size_t index = 0; index < chunks.size(); ++index, ++done)
        {
            if (cancelled()) return takes;
            const auto [start, end] = chunks[index];
            const auto length = end - start;
            std::vector<float> stereo(2 * static_cast<size_t>(length));
            double sourceEnergy = 0;
            for (int i = 0; i < length; ++i)
            {
                const auto sample = source[static_cast<size_t>(start + i)];
                stereo[2 * static_cast<size_t>(i)] = stereo[2 * static_cast<size_t>(i) + 1] = sample;
                sourceEnergy += double(sample) * sample;
            }

            AceRequest request;
            request_init(&request);
            request.task_type = "cover-nofsq"; // Keeps the source timing; plain cover does not.
            request.caption = settings.prompt.isNotEmpty() ? settings.prompt.toStdString()
                                                           : std::string("solo instrument, dry studio recording");
            request.lyrics = "[Instrumental]";
            request.seed = seed;
            placeSteps(request, settings.distance, settings.steps);

            const std::unique_ptr<AceSynthJob, void (*)(AceSynthJob*)> job(
                ace_synth_job_run_dit(synth.get(), &request, stereo.data(), length, nullptr, 0,
                                      stereo.data(), length, nullptr, 0, 1, poll, pollData),
                ace_synth_job_free);
            if (cancelled()) return takes;
            if (!job) throw std::runtime_error("ACE-Step generation failed");
            progress((float(done) + 0.6f) / parts);

            AceAudio audio {};
            const auto failed = ace_synth_job_run_vae(synth.get(), job.get(), &audio, poll, pollData) != 0;
            const std::unique_ptr<AceAudio, void (*)(AceAudio*)> owned(&audio, ace_audio_free);
            if (cancelled()) return takes;
            if (failed || audio.samples == nullptr) throw std::runtime_error("ACE-Step decoding failed");

            std::vector<float> part(static_cast<size_t>(length), 0.0f);
            double partEnergy = 0;
            for (int i = 0; i < std::min(length, audio.n_samples); ++i)
            {
                part[static_cast<size_t>(i)] = 0.5f * (audio.samples[i] + audio.samples[audio.n_samples + i]);
                partEnergy += double(part[static_cast<size_t>(i)]) * part[static_cast<size_t>(i)];
            }
            // The decoder sets its own level for every part; follow the source so that
            // neighbouring parts do not jump.
            const auto gain = chunks.size() > 1 && partEnergy > 0
                ? static_cast<float>(std::sqrt(sourceEnergy / partEnergy)) : 1.0f;

            const auto fadeIn = index == 0 ? 0 : chunks[index - 1].end - start;
            const auto fadeOut = index + 1 == chunks.size() ? 0 : end - chunks[index + 1].start;
            for (int i = 0; i < length; ++i)
            {
                auto weight = 1.0f;
                if (i < fadeIn) weight = (float(i) + 0.5f) / float(fadeIn);
                if (i >= length - fadeOut) weight = (float(length - i) - 0.5f) / float(fadeOut);
                take[static_cast<size_t>(start + i)] += gain * weight * part[static_cast<size_t>(i)];
            }
            progress(float(done + 1) / parts);
        }
        takes.push_back(std::move(take));
    }
    return takes;
}
}
#endif
