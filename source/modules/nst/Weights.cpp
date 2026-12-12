#include "Weights.h"
#include <cstring>
namespace nst::native {
namespace {
class NpyReader final : public mx::io::Reader {
public:
    NpyReader(juce::InputStream& input, uint64_t size, std::string name,
              const std::function<void()>& check) : entry(std::move(name)) {
        storage.setSize(static_cast<size_t>(size));
        size_t copied=0;
        while(copied<size) {
            if (check) check();
            const auto count=input.read(static_cast<char*>(storage.getData())+copied,
                static_cast<int>(std::min<uint64_t>(size-copied, 1u<<26)));
            if(count<=0) throw std::runtime_error("Truncated NPZ entry: "+entry);
            copied+=static_cast<size_t>(count);
        }
    }
    bool is_open() const override { return true; }
    bool good() const override { return true; }
    size_t tell() override { return position; }
    void seek(int64_t offset, std::ios_base::seekdir way) override {
        const auto base = way == std::ios_base::beg ? 0 : way == std::ios_base::end ? storage.getSize() : position;
        const auto start = static_cast<int64_t>(base);
        if (offset < -start || offset > static_cast<int64_t>(storage.getSize()) - start)
            throw std::runtime_error("Invalid NPY seek: " + entry);
        position = static_cast<size_t>(start + offset);
    }
    void read(char* destination, size_t n) override { read(destination, n, position); position += n; }
    void read(char* destination, size_t n, size_t offset) override {
        if (offset > storage.getSize() || n > storage.getSize() - offset) throw std::runtime_error("Truncated NPY: " + entry + " size=" + std::to_string(storage.getSize()) + " read=" + std::to_string(n) + " offset=" + std::to_string(offset));
        std::memcpy(destination, static_cast<const char*>(storage.getData()) + offset, n);
    }
    std::string label() const override { return entry; }
private:
    juce::MemoryBlock storage;
    std::string entry;
    size_t position = 0;
};
}
Weights::Weights(const juce::File& file, std::optional<mx::Dtype> dtype,std::function<void()> check) {
    if (!file.existsAsFile()) throw std::runtime_error("Missing weights: " + file.getFullPathName().toStdString());
    // NumPy writes stored ZIP members with ZIP64 local sizes. Read local
    // records using 64-bit offsets; JUCE's ZIP reader cannot handle these files.
    auto stream=file.createInputStream();
    if(!stream) throw std::runtime_error("Cannot open weights");
    const auto u16=[](const unsigned char* p){return static_cast<uint16_t>(uint16_t(p[0]) | uint16_t(p[1])<<8);};
    const auto u32=[](const unsigned char* p){return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;};
    const auto u64=[&](const unsigned char* p){return uint64_t(u32(p)) | uint64_t(u32(p+4))<<32;};
    while(stream->getPosition()<stream->getTotalLength()) {
        if(check) check();
        unsigned char h[30];
        if(stream->read(h,4)!=4) throw std::runtime_error("Truncated NPZ header");
        const auto signature=u32(h);
        if(signature==0x02014b50 || signature==0x06064b50 || signature==0x06054b50) break;
        if(signature!=0x04034b50 || stream->read(h+4,26)!=26) throw std::runtime_error("Invalid NPZ local header");
        if(u16(h+8)!=0 || (u16(h+6)&9)!=0) throw std::runtime_error("Weights require an uncompressed, unencrypted NumPy NPZ archive");
        std::string filename(static_cast<size_t>(u16(h+26)),'\0');
        if(stream->read(filename.data(),static_cast<int>(filename.size()))!=static_cast<int>(filename.size())) throw std::runtime_error("Truncated NPZ filename");
        std::vector<unsigned char> extra(static_cast<size_t>(u16(h+28)));
        if(stream->read(extra.data(),static_cast<int>(extra.size()))!=static_cast<int>(extra.size())) throw std::runtime_error("Truncated NPZ extras");
        uint64_t size=u32(h+22), compressed=u32(h+18);
        for(size_t pos=0;pos+4<=extra.size();) {
            const auto type=u16(extra.data()+pos); const auto length=static_cast<size_t>(u16(extra.data()+pos+2));pos+=4;
            if(pos+length>extra.size()) throw std::runtime_error("Invalid ZIP64 extra");
            if(type==1) {
                size_t field=pos;
                if(size==0xffffffffu) {if(field+8>pos+length)throw std::runtime_error("Missing ZIP64 size");size=u64(extra.data()+field);field+=8;}
                if(compressed==0xffffffffu) {if(field+8>pos+length)throw std::runtime_error("Missing ZIP64 compressed size");compressed=u64(extra.data()+field);}
            }
            pos+=length;
        }
        if(size!=compressed || size>uint64_t(stream->getTotalLength()-stream->getPosition())) throw std::runtime_error("Invalid NPZ entry size");
        if (!filename.ends_with(".npy")) {
            if (!stream->setPosition(stream->getPosition() + static_cast<int64_t>(size)))
                throw std::runtime_error("Cannot skip NPZ entry: " + filename);
            continue;
        }
        const auto key=filename.substr(0,filename.size()-4);
        auto value=mx::load(std::make_shared<NpyReader>(*stream,size,key,check));
        if(dtype && key!="META" && key!="TOKENIZER_MODEL" && !key.starts_with("cond.")) value=mx::astype(value,*dtype);
        mx::eval(value);
        if (!tensors.emplace(key,std::move(value)).second) throw std::runtime_error("Duplicate tensor: "+key);
    }
    if(tensors.empty()) throw std::runtime_error("Empty NPZ archive");
}
const Tensor& Weights::at(const std::string& name) const {
    auto it=tensors.find(name);
    if(it==tensors.end()) throw std::runtime_error("Missing tensor: " + name);
    return it->second;
}
std::string Weights::bytes(const std::string& name) const {
    const auto& a=at(name);
    if(a.dtype()!=mx::uint8) throw std::runtime_error("Expected uint8 metadata: " + name);
    return {reinterpret_cast<const char*>(a.data<uint8_t>()),a.size()};
}
Tensor linear(const Tensor& x,const Weights& weights,const std::string& prefix) {
    auto w=weights.at(prefix+".weight");
    if(w.ndim()!=2) w=mx::reshape(w,{w.shape(0),-1});
    auto y=mx::matmul(x,mx::transpose(w));
    return weights.contains(prefix+".bias") ? y+weights.at(prefix+".bias") : y;
}
Tensor silu(const Tensor& x) { return x*mx::sigmoid(x); }
Tensor gelu(const Tensor& x) { return x*Tensor(0.5f,x.dtype())*(Tensor(1.f,x.dtype())+mx::tanh(Tensor(0.7978845608f,x.dtype())*(x+Tensor(0.044715f,x.dtype())*mx::power(x,Tensor(3,x.dtype()))))); }
Tensor gemmaNorm(const Tensor& x,const Tensor& w,float eps) {
    auto f=mx::astype(x,mx::float32);
    return mx::astype(f*mx::rsqrt(mx::mean(f*f,-1,true)+Tensor(eps))*(Tensor(1.f)+mx::astype(w,mx::float32)),x.dtype());
}
Tensor sliceAxis(const Tensor& x,int axis,int start,int end) {
    if(axis<0) axis+=x.ndim();
    auto begin=mx::Shape(static_cast<size_t>(x.ndim()),0),stop=x.shape(); begin[static_cast<size_t>(axis)]=start;stop[static_cast<size_t>(axis)]=end;
    return mx::slice(x,begin,stop);
}
}
