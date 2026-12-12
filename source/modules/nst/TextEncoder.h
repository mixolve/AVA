#pragma once
#include "Weights.h"
#include <sentencepiece_processor.h>
namespace nst::native {
class TextEncoder {
public:
    explicit TextEncoder(const juce::File&,std::function<void()> check = {});
    std::pair<Tensor,Tensor> encode(const std::string&,int length=256) const;
private:
    Weights weights;
    std::function<void()> check;
    sentencepiece::SentencePieceProcessor tokenizer;
    int dim=768,layers=12,heads=12,headDim=64,pad=0;
    float eps=1e-6f,softcap=50.f,queryScale=0.125f;
};
}
