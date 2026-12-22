#include "Job.h"
#include "AceRender.h"
#include "ChunkPlan.h"
#include "RequiredWeights.h"
#include "TextEncoder.h"
#include "Networks.h"
#include "NoiseSchedule.h"
#include <mutex>
#include <cmath>
#include <chrono>
#include <soxr.h>
namespace nst::native {
namespace {
// MLX device/allocator state is shared. Serialize offline jobs across NST instances.
std::timed_mutex engineMutex;
struct Cancelled final : std::exception {};
using Clock=std::chrono::steady_clock;
std::vector<float> readMono(const juce::File& file, int targetRate = modelSampleRate) {
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(),true));
    if(!reader || reader->lengthInSamples<=1 || reader->lengthInSamples>INT_MAX
        || !std::isfinite(reader->sampleRate) || reader->sampleRate<=0) throw std::runtime_error("Invalid source WAV");
    juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels),static_cast<int>(reader->lengthInSamples));
    if(!reader->read(&buffer,0,buffer.getNumSamples(),0,true,true)) throw std::runtime_error("Cannot read source WAV");
    std::vector<float> mono(static_cast<size_t>(buffer.getNumSamples()),0.f);
    for(int ch=0;ch<buffer.getNumChannels();++ch) for(int i=0;i<buffer.getNumSamples();++i) mono[static_cast<size_t>(i)]+=buffer.getSample(ch,i)/static_cast<float>(buffer.getNumChannels());
    if (!juce::approximatelyEqual(reader->sampleRate, static_cast<double>(targetRate))) {
        const auto length=static_cast<double>(mono.size())*static_cast<double>(targetRate)/reader->sampleRate;
        if (!std::isfinite(length) || length<2 || length>INT_MAX-1) throw std::runtime_error("Invalid resampled audio length");
        const int count=static_cast<int>(std::llround(length));
        std::vector<float> resampled(static_cast<size_t>(count)+1);
        size_t consumed=0,produced=0;
        const auto io=soxr_io_spec(SOXR_FLOAT32_I,SOXR_FLOAT32_I);
        const auto quality=soxr_quality_spec(SOXR_HQ,0);
        const auto error=soxr_oneshot(reader->sampleRate,targetRate,1,mono.data(),mono.size(),&consumed,
            resampled.data(),resampled.size(),&produced,&io,&quality,nullptr);
        if(error || consumed!=mono.size())throw std::runtime_error(error?error:"Incomplete resampling");
        if (produced<2) throw std::runtime_error("Resampled audio is too short");
        resampled.resize(produced);
        mono=std::move(resampled);
    }
    for(auto value:mono) if(!std::isfinite(value)) throw std::runtime_error("Non-finite source audio");
    return mono;
}
void writeAudio(const juce::File& file, const std::vector<float>& first,
                const std::vector<float>* second = nullptr, int rate = modelSampleRate)
{
    if (first.empty() || first.size() > INT_MAX || (second != nullptr && first.size() != second->size()))
        throw std::runtime_error("Invalid render length");

    juce::AudioBuffer<float> buffer(second != nullptr ? 2 : 1, int(first.size()));
    const auto copyVoice = [&buffer](int channel, const std::vector<float>& voice)
    {
        if (!std::all_of(voice.begin(), voice.end(), [](float sample) { return std::isfinite(sample); }))
            throw std::runtime_error("Model produced non-finite audio");
        buffer.copyFrom(channel, 0, voice.data(), int(voice.size()));
    };
    copyVoice(0, first);
    if (second != nullptr) copyVoice(1, *second);

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (!stream) throw std::runtime_error("Cannot create render WAV");
    auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}
        .withSampleRate(rate).withNumChannels(buffer.getNumChannels()).withBitsPerSample(32));
    if (!writer || !writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples()))
        throw std::runtime_error("Cannot write render WAV");
}
// Brings a generated take close to the level of its source.
void matchLevel(std::vector<float>& take, const std::vector<float>& source)
{
    double sourceEnergy = 0, takeEnergy = 0;
    for (size_t i = 0; i < take.size(); ++i)
    {
        sourceEnergy += double(source[i]) * source[i];
        takeEnergy += double(take[i]) * take[i];
    }
    const auto takeRms = std::sqrt(takeEnergy / double(take.size()));
    if (takeRms <= 1e-8) return;
    const auto gain = static_cast<float>(std::min(2.0, .85 * std::sqrt(sourceEnergy / double(take.size())) / takeRms));
    for (auto& value : take) value *= gain;
}
Tensor guided(const DiT& dit,const Tensor& x,const Tensor& time,const Tensor& cross,const Tensor& global,
              const std::optional<Tensor>& negative,float cfg,float apg) {
    if(cfg==1.f) return dit(x,time,cross,global);
    auto y=dit(mx::concatenate({x,x},0),mx::concatenate({time,time},0),mx::concatenate({cross,*negative},0),mx::concatenate({global,global},0));
    auto parts=mx::split(y,2,0);
    auto sigma=mx::reshape(mx::astype(time,mx::float32),{-1,1,1});
    auto f=mx::astype(x,mx::float32);
    auto conditioned=f-mx::astype(parts[0],mx::float32)*sigma;
    auto unconditioned=f-mx::astype(parts[1],mx::float32)*sigma;
    auto diff=conditioned-unconditioned;
    if(apg>0.f && cfg>1.f) {
        auto norm=mx::sqrt(mx::sum(conditioned*conditioned,std::vector<int>{-2,-1},true));
        auto unit=conditioned/mx::maximum(norm,Tensor(1e-8f));
        auto parallel=mx::sum(diff*unit,std::vector<int>{-2,-1},true)*unit;
        diff=apg>=1.f?diff-parallel:Tensor(apg)*(diff-parallel)+Tensor(1-apg)*diff;
    }
    return mx::astype((f-(conditioned+Tensor(cfg-1)*diff))/sigma,x.dtype());
}
}
RenderJob::RenderJob(RenderRequest request) : worker([this,jobRequest=std::move(request)]() mutable {run(std::move(jobRequest));}) {}
RenderJob::~RenderJob(){cancel();if(worker.joinable())worker.join();}
void RenderJob::run(RenderRequest request) {
    const auto started=Clock::now();
    std::unique_lock<std::timed_mutex> lock(engineMutex,std::defer_lock);
    const auto check=[&]{if(cancelled.load())throw Cancelled();};
    try {
        check();
        if (std::find(request.outputs.begin(), request.outputs.end(), request.input) != request.outputs.end())
            throw std::runtime_error("Render output must differ from input");
        if (request.voiceCount != 1 && request.voiceCount != 2)
            throw std::runtime_error("Invalid render voice count");
        if(!std::isfinite(request.strength) || request.strength<static_cast<float>(minStrength) || request.strength>static_cast<float>(maxStrength)
           || request.steps<1 || request.seedFirst<0 || request.seedFirst>maxSeed || request.seedSecond<0 || request.seedSecond>maxSeed || request.steps>maxSteps || !std::isfinite(request.cfg) || request.cfg<0.f || request.cfg>4.f
           || !std::isfinite(request.apg) || request.apg<0.f || request.apg>1.f || !isChunkCount(request.chunkCount))
            throw std::runtime_error("Invalid render settings");
        while(!lock.try_lock_for(std::chrono::milliseconds(50)))check();
        check();
        if (request.aceStep) {
#if AVA_NST_ACE
            const auto source = readMono(request.input, aceSampleRate);
            percentage = 5;
            AceTakes settings;
            settings.weights = request.weights;
            settings.prompt = request.prompt;
            settings.steps = request.steps;
            settings.chunks = request.chunkCount;
            settings.distance = (request.strength - static_cast<float>(minStrength))
                              / static_cast<float>(maxStrength - minStrength);
            settings.seeds.push_back(request.seedFirst);
            if (request.voiceCount == 2) settings.seeds.push_back(request.seedSecond);
            auto takes = renderAceTakes(settings, source, [this]{ return cancelled.load(); },
                [this](float fraction){ percentage = 5 + static_cast<int>(90.f * fraction); });
            check();
            for (auto& take : takes) matchLevel(take, source);
            writeAudio(request.outputs[0], takes[0], nullptr, aceSampleRate);
            if (takes.size() == 2) {
                writeAudio(request.outputs[1], takes[1], nullptr, aceSampleRate);
                writeAudio(request.outputs[2], takes[0], &takes[1], aceSampleRate);
            }
            percentage = 100;
            result = 0;
            finished = true;
            return;
#else
            throw std::runtime_error("ACE-Step is not available in this build");
#endif
        }
#if JUCE_WINDOWS
        const auto dtype=mx::float32;
        mx::set_default_device(mx::Device::cpu);
#else
        const bool gpu=mx::is_available(mx::Device::gpu);
        const auto dtype=gpu?mx::float16:mx::float32;
        mx::set_default_device(gpu?mx::Device::gpu:mx::Device::cpu);
#endif
        mx::reset_peak_memory();
        auto source = readMono(request.input);
        percentage = 5;
        const auto total = static_cast<int>(source.size());
        const auto chunks = planChunks(total, request.chunkCount);
        const int passes = request.voiceCount;
        const int partCount = passes * static_cast<int>(chunks.size());
        std::vector<std::vector<float>> takes;
        double modelSeconds=0;
        const auto useNegativePrompt = request.cfg != 1.f && request.negativePrompt.isNotEmpty();
        Tensor embeds = mx::zeros({1}), mask = mx::zeros({1});
        Tensor negativeEmbeds = mx::zeros({1}), negativeMask = mx::zeros({1});
        {
            TextEncoder text(request.weights.getChildFile(textEncoderWeights), check);
            check();
            std::tie(embeds, mask) = text.encode(request.prompt.toStdString());
            if (useNegativePrompt)
                std::tie(negativeEmbeds, negativeMask) = text.encode(request.negativePrompt.toStdString());
        }
        check();
        mx::clear_cache();

        for(int pass=0;pass<passes;++pass){
            std::vector<float> take(static_cast<size_t>(total));
            for (size_t index = 0; index < chunks.size(); ++index) {
                check();
                const auto partStarted = Clock::now();
                const auto [start, end] = chunks[index];
                const auto actual = end - start;
                if (actual > INT_MAX - (samplesPerLatent - 1))
                    throw std::runtime_error("Audio block is too long. Select a split in ABOUT.");
                const auto seconds = static_cast<float>(actual) / modelSampleRate;
                const auto latentCount = (actual + samplesPerLatent - 1) / samplesPerLatent;
                const auto padded = latentCount * samplesPerLatent;
                const auto part = pass * static_cast<int>(chunks.size()) + static_cast<int>(index);
                const auto report = [&](float fraction)
                {
                    percentage = 5 + static_cast<int>(90 * (static_cast<float>(part) + fraction)
                                                       / static_cast<float>(partCount));
                };

                std::vector<float> stereo(2 * static_cast<size_t>(padded), 0.f);
                // Keep the reference PCM16 quantization before encoding.
                for (int i = 0; i < actual; ++i)
                {
                    const auto sample = std::clamp(source[static_cast<size_t>(start + i)], -1.f, 32767.f / 32768.f);
                    const auto quantized = std::floor(sample * 32768.f) / 32768.f;
                    stereo[static_cast<size_t>(i)] = quantized;
                    stereo[static_cast<size_t>(padded) + static_cast<size_t>(i)] = quantized;
                }
                report(.2f);
                check();
                auto audio=Tensor(stereo.data(),{1,2,padded},mx::float32);
                auto patches=mx::reshape(mx::transpose(mx::reshape(audio,{1,2,padded/256,256}),{0,1,3,2}),{1,512,padded/256});
                Tensor initial=mx::zeros({1});
                {
                    AudioCodec encoder(request.weights.getChildFile(encoderWeights),false,check);
                    initial=mx::astype(encoder(patches),dtype);mx::eval(initial);
                }
                report(.3f);check();mx::clear_cache();
                Tensor sampled=mx::zeros({1});
                const uint64_t seed=static_cast<uint64_t>((pass==0?request.seedFirst:request.seedSecond)+static_cast<int>(index));
                {
                    DiT dit(request.weights.getChildFile(diffusionWeights),dtype,check);
                    auto [cross,global]=dit.conditioning(embeds,mask,seconds);
                    std::optional<Tensor> negative;
                    if(request.cfg!=1.f)negative=useNegativePrompt?dit.conditioning(negativeEmbeds,negativeMask,seconds).first:mx::zeros_like(cross);
                    auto key=mx::random::key(seed);
                    auto noise=mx::random::normal({1,256,latentCount},dtype,key);
                    sampled=initial*Tensor(1-request.strength,dtype)+noise*Tensor(request.strength,dtype);
                    const auto times=pingpongSchedule(request.steps,request.strength);
                    auto schedule=Tensor(times.data(),{request.steps+1},mx::float32);
                    auto samplerKey=mx::random::key(seed+1);
                    for(int step=0;step<request.steps;++step){
                        check();auto current=mx::take(schedule,step),next=mx::take(schedule,step+1);
                        auto time=current*mx::ones({1},dtype);
                        auto velocity=guided(dit,sampled,time,cross,global,negative,request.cfg,request.apg);
                        auto denoised=sampled-mx::astype(current,dtype)*velocity;
                        if(step<request.steps-1 && next.item<float>()>0){
                            auto keys=mx::random::split(samplerKey);samplerKey=keys.first;
                            auto n=mx::random::normal(sampled.shape(),dtype,keys.second);
                            sampled=mx::astype(Tensor(1.f)-next,dtype)*denoised+mx::astype(next,dtype)*n;
                        }else sampled=denoised;
                        mx::eval(sampled);report(.35f+.48f*static_cast<float>(step+1)/static_cast<float>(request.steps));
                    }
                }
                check();mx::clear_cache();
                Tensor decoded=mx::zeros({1});
                {
                    AudioCodec decoder(request.weights.getChildFile(decoderWeights),true,check);
                    auto p=decoder(mx::astype(sampled,mx::float32));
                    decoded=mx::reshape(mx::transpose(mx::reshape(p,{1,2,256,latentCount*16}),{0,1,3,2}),{1,2,padded});mx::eval(decoded);
                }
                auto generated=mx::reshape(sliceAxis(decoded,1,1,2),{1,padded});mx::eval(generated);
                const float* data=generated.data<float>();
                const auto overlap = index == 0 ? 0 : chunks[index - 1].end - start;
                for (int i = 0; i < overlap; ++i)
                {
                    auto& sample = take[static_cast<size_t>(start + i)];
                    sample = std::lerp(sample, data[i], static_cast<float>(i + 1) / static_cast<float>(overlap + 1));
                }
                std::copy(data + overlap, data + actual, take.begin() + start + overlap);
                modelSeconds+=std::chrono::duration<double>(Clock::now()-partStarted).count();report(1.f);mx::clear_cache();
            }
            matchLevel(take, source);
            takes.push_back(std::move(take));
        }
        check();
        writeAudio(request.outputs[0], takes[0]);
        if (passes == 2)
        {
            check();
            writeAudio(request.outputs[1], takes[1]);
            check();
            writeAudio(request.outputs[2], takes[0], &takes[1]);
        }
        check();
        const auto wall=std::chrono::duration<double>(Clock::now()-started).count();
        request.log.replaceWithText("NST_RENDER_TIMING MODEL: "+juce::String(modelSeconds,2)+" S | TOTAL: "+juce::String(wall,2)+" S | BLOCKS: "+juce::String(static_cast<int>(chunks.size()))+" | CHUNKS: "+juce::String(partCount)+" | PEAK MODEL MEMORY: "+juce::String(static_cast<double>(mx::get_peak_memory())/1e9,2)+" GB\n");
        result = 0;
    }catch(const Cancelled&){request.log.replaceWithText("Render stopped\n");result=143;}
     catch(const std::exception& e){request.log.replaceWithText(juce::String::fromUTF8(e.what())+"\n");result=1;}
    if(lock.owns_lock())mx::clear_cache();
    finished.store(true);
}
}
