#include "TextEncoder.h"
#include <cmath>
namespace nst::native {
TextEncoder::TextEncoder(const juce::File& file,std::function<void()> callback):weights(file,{},callback),check(std::move(callback)) {
    const auto config=juce::JSON::parse(juce::String::fromUTF8(weights.bytes("META").c_str()));
    if(auto* object=config.getDynamicObject()) {
        const auto get=[&](const char* key) {
            if (!object->hasProperty(key)) throw std::runtime_error(std::string("Missing T5Gemma metadata: ")+key);
            const auto value=static_cast<double>(object->getProperty(key));
            if (!std::isfinite(value)) throw std::runtime_error("Invalid T5Gemma metadata value");
            return value;
        };
        const auto integer=[&](const char* key) {
            const auto value=get(key);
            if (value<0 || value>1'000'000 || value!=std::floor(value))
                throw std::runtime_error("Invalid T5Gemma integer metadata");
            return static_cast<int>(value);
        };
        dim=integer("hidden_size");layers=integer("num_hidden_layers");
        heads=integer("num_attention_heads");headDim=integer("head_dim");
        pad=integer("pad_token_id");eps=static_cast<float>(get("rms_norm_eps"));
        softcap=static_cast<float>(get("attn_logit_softcapping"));queryScale=static_cast<float>(1/std::sqrt(get("query_pre_attn_scalar")));
    } else throw std::runtime_error("Invalid T5Gemma metadata");
    if (dim<=0 || layers<=0 || heads<=0 || headDim<=0 || headDim%2!=0 || pad<0
        || eps<=0 || softcap<=0 || !std::isfinite(queryScale) || queryScale<=0)
        throw std::runtime_error("Unsupported T5Gemma metadata");
    const auto status=tokenizer.LoadFromSerializedProto(weights.bytes("TOKENIZER_MODEL"));
    if(!status.ok()) throw std::runtime_error(status.ToString());
}
std::pair<Tensor,Tensor> TextEncoder::encode(const std::string& prompt,int length) const {
    std::vector<int> tokens;
    const auto status=tokenizer.Encode(prompt,&tokens);if(!status.ok()) throw std::runtime_error(status.ToString());
    if(length<=0) throw std::runtime_error("Invalid text sequence length");
    const auto sequenceSize=static_cast<size_t>(length);
    tokens.resize(std::min(tokens.size(),sequenceSize));
    std::vector<int32_t> ids(sequenceSize,pad),mask(sequenceSize,0),visible(sequenceSize,0);
    for(size_t i=0;i<tokens.size();++i){ids[i]=tokens[i];mask[i]=visible[i]=1;}
    if(tokens.empty()) visible[0]=1;
    Tensor input(ids.data(),{1,length},mx::int32),maskTensor(mask.data(),{1,length},mx::int32);
    auto x=mx::astype(mx::take(weights.at("embed_tokens.weight"),input,0),mx::float16);
    x=x*Tensor(std::sqrt(static_cast<float>(dim)),x.dtype());
    auto inv=mx::astype(weights.at("rope_inv_freq"),mx::float32);
    auto frequencies=mx::outer(mx::arange(length,mx::float32),inv);
    auto angles=mx::concatenate({frequencies,frequencies},-1);
    auto cosine=mx::reshape(mx::astype(mx::cos(angles),x.dtype()),{1,1,length,headDim});
    auto sine=mx::reshape(mx::astype(mx::sin(angles),x.dtype()),{1,1,length,headDim});
    auto addMask=mx::reshape(mx::astype((Tensor(1.f)-mx::astype(Tensor(visible.data(),{1,length},mx::int32),mx::float32))*Tensor(-1e9f),x.dtype()),{1,1,1,length});
    const auto rotate=[&](const Tensor& a){return mx::concatenate({-sliceAxis(a,-1,headDim/2,headDim),sliceAxis(a,-1,0,headDim/2)},-1);};
    const auto head=[&](const Tensor& a){return mx::transpose(mx::reshape(a,{1,length,heads,headDim}),{0,2,1,3});};
    for(int i=0;i<layers;++i) {
        if(check)check();
        const auto p="layers."+std::to_string(i)+".";
        auto h=gemmaNorm(x,weights.at(p+"pre_self_attn_layernorm.weight"),eps);
        auto q=head(linear(h,weights,p+"self_attn.q_proj"));
        auto k=head(linear(h,weights,p+"self_attn.k_proj"));
        auto v=head(linear(h,weights,p+"self_attn.v_proj"));
        q=q*cosine+rotate(q)*sine;k=k*cosine+rotate(k)*sine;
        auto logits=mx::matmul(q,mx::transpose(k,{0,1,3,2}));
        logits=logits*Tensor(queryScale,logits.dtype());
        logits=mx::tanh(logits/Tensor(softcap,logits.dtype()))*Tensor(softcap,logits.dtype())+addMask;
        auto probabilities=mx::astype(mx::softmax(mx::astype(logits,mx::float32),-1),v.dtype());
        auto attended=mx::reshape(mx::transpose(mx::matmul(probabilities,v),{0,2,1,3}),{1,length,heads*headDim});
        h=gemmaNorm(linear(attended,weights,p+"self_attn.o_proj"),weights.at(p+"post_self_attn_layernorm.weight"),eps);
        x=x+h;
        h=gemmaNorm(x,weights.at(p+"pre_feedforward_layernorm.weight"),eps);
        h=linear(gelu(linear(h,weights,p+"mlp.gate_proj"))*linear(h,weights,p+"mlp.up_proj"),weights,p+"mlp.down_proj");
        x=x+gemmaNorm(h,weights.at(p+"post_feedforward_layernorm.weight"),eps);
        mx::eval(x);
    }
    auto result=gemmaNorm(x,weights.at("norm.weight"),eps);
    mx::eval(result);return {result,maskTensor};
}
}
