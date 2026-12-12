#pragma once

#include <array>

namespace nst
{
inline constexpr auto diffusionWeights = "dit_medium_f16.npz";
inline constexpr auto decoderWeights = "same_l_decoder_f32.npz";
inline constexpr auto encoderWeights = "same_l_encoder_f32.npz";
inline constexpr auto textEncoderWeights = "t5gemma_f16.npz";
inline constexpr std::array modelFiles { diffusionWeights, decoderWeights, encoderWeights, textEncoderWeights };
}
