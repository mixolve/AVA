#include "Networks.h"
#include <cmath>
namespace nst::native {
namespace {
constexpr float pi=3.14159265358979323846f;
Tensor scalar(float value,const Tensor& like) { return Tensor(value,like.dtype()); }
Tensor dyt(const Tensor& x,const Weights& w,const std::string& p) {
    return w.at(p+".gamma")*mx::tanh(w.at(p+".alpha")*x)+w.at(p+".beta");
}
Tensor heads(const Tensor& x,int n=24,int d=64) {
    return mx::transpose(mx::reshape(x,{x.shape(0),x.shape(1),n,d}),{0,2,1,3});
}
Tensor unheads(const Tensor& x) {
    return mx::reshape(mx::transpose(x,{0,2,1,3}),{x.shape(0),x.shape(2),x.shape(1)*x.shape(3)});
}
Tensor rope(const Tensor& x) { return mx::fast::rope(x,32,false,10000.f,1.f,0); }
Tensor diffAttention(const Tensor& q,const Tensor& k,const Tensor& v,const Tensor& q2,const Tensor& k2,
                     const std::optional<Tensor>& mask={}) {
    auto combined=mx::fast::scaled_dot_product_attention(mx::concatenate({q,q2},1),mx::concatenate({k,k2},1),
        mx::concatenate({v,v},1),0.125f,"",mask);
    auto parts=mx::split(combined,2,1);return parts[0]-parts[1];
}
Tensor swa(const Tensor& x,const Weights& w,const std::string& p) {
    auto parts=mx::split(linear(x,w,p+".to_qkv"),5,-1);
    auto q=rope(dyt(heads(parts[0]),w,p+".q_norm"));
    auto k=rope(dyt(heads(parts[1]),w,p+".k_norm"));
    auto v=heads(parts[2]);
    auto q2=rope(dyt(heads(parts[3]),w,p+".q_norm"));
    auto k2=rope(dyt(heads(parts[4]),w,p+".k_norm"));
    Tensor output=mx::zeros_like(q);
    const int B=q.shape(0),H=24,T=q.shape(2),D=64,G=T/17,W=51;
    if(T<=17) output=diffAttention(q,k,v,q2,k2);
    else {
        auto zero=mx::zeros({B,H,17,D},q.dtype());
        const auto window=[&](const Tensor& a) {
            auto padded=mx::concatenate({zero,a,zero},2);
            auto windows=mx::as_strided(padded,{B,H,G,W,D},
                {static_cast<int64_t>(H*(T+34)*D),static_cast<int64_t>((T+34)*D),17*D,D,1},0);
            return mx::reshape(mx::transpose(windows,{0,2,1,3,4}),{B*G,H,W,D});
        };
        const auto query=[&](const Tensor& a){return mx::reshape(mx::transpose(mx::reshape(a,{B,H,G,17,D}),{0,2,1,3,4}),{B*G,H,17,D});};
        std::vector<float> values(static_cast<size_t>(G*17*W));
        for(int g=0;g<G;++g) for(int i=0;i<17;++i) for(int j=0;j<W;++j)
            values[static_cast<size_t>((g*17+i)*W+j)]=(j>=i && j<=i+34 && g*17+j>=17 && g*17+j<T+17)?0.f:-1e9f;
        auto mask=mx::astype(Tensor(values.data(),{1,G,17,W},mx::float32),q.dtype());
        mask=mx::reshape(mx::broadcast_to(mask,{B,G,17,W}),{B*G,1,17,W});
        auto difference=diffAttention(query(q),window(k),window(v),query(q2),window(k2),mask);
        output=mx::reshape(mx::transpose(mx::reshape(difference,{B,G,H,17,D}),{0,2,1,3,4}),{B,H,T,D});
    }
    return linear(unheads(output),w,p+".to_out");
}
Tensor differential(const Tensor& x,const Tensor* context,const Weights& w,const std::string& p) {
    std::vector<Tensor> queries,keys;
    if(context){ queries=mx::split(linear(x,w,p+".to_q"),2,-1);keys=mx::split(linear(*context,w,p+".to_kv"),3,-1); }
    else {auto a=mx::split(linear(x,w,p+".to_qkv"),5,-1);queries={a[0],a[3]};keys={a[1],a[4],a[2]};}
    auto q=mx::fast::rms_norm(heads(queries[0]),w.at(p+".q_norm.weight"),1e-6f);
    auto q2=mx::fast::rms_norm(heads(queries[1]),w.at(p+".q_norm.weight"),1e-6f);
    auto k=mx::fast::rms_norm(heads(keys[0]),w.at(p+".k_norm.weight"),1e-6f);
    auto k2=mx::fast::rms_norm(heads(keys[1]),w.at(p+".k_norm.weight"),1e-6f);
    if(!context){q=rope(q);q2=rope(q2);k=rope(k);k2=rope(k2);}
    // The reference DiT evaluates each branch separately. The codec uses packed attention.
    auto out=mx::fast::scaled_dot_product_attention(q,k,heads(keys[2]),0.125f)
             -mx::fast::scaled_dot_product_attention(q2,k2,heads(keys[2]),0.125f);
    return linear(unheads(out),w,p+".to_out");
}
Tensor mlp(const Tensor& x,const Weights& w,const std::string& p) {
    return linear(silu(linear(x,w,p+".0")),w,p+".2");
}
Tensor fourier(const Tensor& input,int dims=256,bool timestep=false) {
    auto t=mx::reshape(mx::astype(input,mx::float32),{-1,1});
    auto ramp=timestep?mx::linspace(0.f,1.f,dims/2,mx::float32):mx::arange(dims/2,mx::float32)/Tensor(static_cast<float>(dims/2-1));
    auto freq=mx::exp(ramp*Tensor(static_cast<float>(std::log(10000.0)-std::log(0.5)))+Tensor(static_cast<float>(std::log(0.5))));
    auto angle=timestep?t*(freq*Tensor(2.f)*Tensor(pi)):t*freq*Tensor(2.f)*Tensor(pi);return mx::concatenate({mx::cos(angle),mx::sin(angle)},-1);
}
}
AudioCodec::AudioCodec(const juce::File& path,bool decoder,CheckCancelled callback)
    :weights(path,mx::float32,callback),decoding(decoder),check(std::move(callback)){}
Tensor AudioCodec::operator()(const Tensor& input) const {
    const int B=input.shape(0),T=decoding?input.shape(2):input.shape(2)/16;
    Tensor x=mx::transpose(input,{0,2,1});
    if(decoding) {
        x=linear(x*weights.at("running_std"),weights,"project_in");
        auto latent=mx::reshape(x,{B,T,1,1536});
        auto tokens=mx::broadcast_to(mx::reshape(weights.at("new_tokens"),{1,1,1,1536}),{B,T,16,1536});
        x=mx::reshape(mx::concatenate({latent,tokens},2),{B,T*17,1536});
    } else {
        x=linear(x,weights,"mapping");
        auto grouped=mx::reshape(x,{B*T,16,1536});
        auto tokens=mx::broadcast_to(weights.at("new_tokens"),{B*T,1,1536});
        x=mx::reshape(mx::concatenate({grouped,tokens},1),{B,T*17,1536});
    }
    for(int i=0;i<12;++i){
        if(check)check();
        auto p="blocks."+std::to_string(i)+".";
        x=x+swa(dyt(x,weights,p+"pre_norm"),weights,p+"attn");
        auto parts=mx::split(linear(dyt(x,weights,p+"ff_norm"),weights,p+"ff.glu_proj"),2,-1);
        auto gated=parts[0]*(decoding && i>=5?mx::sin(parts[1]*scalar(pi,parts[1])):silu(parts[1]));
        x=x+linear(gated,weights,p+"ff.proj_out");mx::eval(x);
    }
    x=mx::reshape(x,{B,T,17,1536});
    if(decoding){
        x=mx::reshape(sliceAxis(x,2,1,17),{B,T*16,1536});
        return mx::transpose(linear(x,weights,"mapping"),{0,2,1});
    }
    x=mx::reshape(sliceAxis(x,2,16,17),{B,T,1536});
    x=mx::transpose(linear(x,weights,"project_out"),{0,2,1});
    return (x*weights.at("scaling_factor")+weights.at("bias"))/weights.at("running_std");
}
DiT::DiT(const juce::File& path,mx::Dtype dtype,CheckCancelled callback):weights(path,dtype,callback),check(std::move(callback)){}
std::pair<Tensor,Tensor> DiT::conditioning(const Tensor& embeds,const Tensor& mask,float seconds) const {
    const auto dtype=weights.at("transformer.project_in.weight").dtype();
    auto e=mx::astype(embeds,dtype),m=mx::reshape(mx::astype(mask,dtype),{mask.shape(0),mask.shape(1),1});
    auto pad=mx::reshape(mx::astype(weights.at("cond.padding_embedding"),dtype),{1,1,-1});
    e=e*m+pad*(scalar(1.f,m)-m);
    auto features=fourier(Tensor({std::clamp(seconds,0.f,384.f)/384.f}));
    auto secondsEmbed=mx::matmul(features,mx::transpose(mx::astype(weights.at("cond.seconds_total_weight"),mx::float32)))
                     +mx::astype(weights.at("cond.seconds_total_bias"),mx::float32);
    secondsEmbed=mx::astype(secondsEmbed,dtype);
    auto token=mx::reshape(secondsEmbed,{1,1,768});
    return {mx::concatenate({e,token},1),secondsEmbed};
}
Tensor DiT::operator()(const Tensor& input,const Tensor& time,const Tensor& cross,const Tensor& global) const {
    const int B=input.shape(0),T=input.shape(2);
    auto context=mlp(cross,weights,"to_cond_embed");
    auto globalEmbed=mlp(global,weights,"to_global_embed")+mlp(fourier(time,256,true),weights,"to_timestep_embed");
    auto x=mx::transpose(input,{0,2,1});
    x=linear(x,weights,"preprocess_conv")+x;
    x=linear(x,weights,"transformer.project_in");
    auto memory=mx::broadcast_to(mx::reshape(weights.at("transformer.memory_tokens"),{1,64,1536}),{B,64,1536});
    x=mx::concatenate({memory,x},1);
    auto g=mlp(globalEmbed,weights,"transformer.global_cond_embedder");
    for(int i=0;i<24;++i){
        if(check)check();
        auto p="transformer.layers."+std::to_string(i)+".";
        auto gates=mx::split(mx::reshape(weights.at(p+"to_scale_shift_gate")+g,{B,1,9216}),6,-1);
        auto h=mx::fast::rms_norm(x,weights.at(p+"pre_norm.weight"),1e-5f);
        h=h*(scalar(1.f,h)+gates[0])+gates[1];
        x=x+differential(h,nullptr,weights,p+"self_attn")*mx::sigmoid(scalar(1.f,h)-gates[2]);
        x=x+differential(mx::fast::rms_norm(x,weights.at(p+"cross_attend_norm.weight"),1e-5f),&context,weights,p+"cross_attn");
        auto local=mlp(mx::zeros({B,T,257},mx::float32),weights,p+"to_local_embed.seq");
        x=x+mx::concatenate({mx::zeros({B,64,1536},local.dtype()),local},1);
        h=mx::fast::rms_norm(x,weights.at(p+"ff_norm.weight"),1e-5f);
        h=h*(scalar(1.f,h)+gates[3])+gates[4];
        auto parts=mx::split(linear(h,weights,p+"ff.ff.0.proj"),2,-1);
        h=linear(parts[0]*silu(parts[1]),weights,p+"ff.ff.2");
        x=x+h*mx::sigmoid(scalar(1.f,h)-gates[5]);mx::eval(x);
    }
    x=linear(sliceAxis(x,1,64,T+64),weights,"transformer.project_out");
    x=linear(x,weights,"postprocess_conv")+x;return mx::transpose(x,{0,2,1});
}
}
