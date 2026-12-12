#pragma once
#include <juce_core/juce_core.h>
#include <mlx/mlx.h>
#include <unordered_map>
#include <string>
#include <functional>
namespace nst::native {
namespace mx = mlx::core;
using Tensor = mx::array;
class Weights {
public:
    explicit Weights(const juce::File&, std::optional<mx::Dtype> dtype = {}, std::function<void()> check = {});
    const Tensor& at(const std::string&) const;
    bool contains(const std::string& key) const { return tensors.contains(key); }
    std::string bytes(const std::string&) const;
private:
    std::unordered_map<std::string, Tensor> tensors;
};
Tensor linear(const Tensor&, const Weights&, const std::string&);
Tensor silu(const Tensor&);
Tensor gelu(const Tensor&);
Tensor gemmaNorm(const Tensor&, const Tensor&, float eps = 1e-6f);
Tensor sliceAxis(const Tensor&, int axis, int start, int end);
}
