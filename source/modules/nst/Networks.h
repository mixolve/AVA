#pragma once
#include "Weights.h"
#include <functional>
namespace nst::native {
using CheckCancelled = std::function<void()>;
class AudioCodec {
public:
    AudioCodec(const juce::File&, bool decoder, CheckCancelled = {});
    Tensor operator()(const Tensor&) const;
private:
    Weights weights;
    bool decoding;
    CheckCancelled check;
};
class DiT {
public:
    DiT(const juce::File&, mx::Dtype, CheckCancelled = {});
    Tensor operator()(const Tensor& x,const Tensor& time,const Tensor& cross,const Tensor& global) const;
    std::pair<Tensor,Tensor> conditioning(const Tensor& embeds,const Tensor& mask,float seconds) const;
private:
    Weights weights;
    CheckCancelled check;
};
}
