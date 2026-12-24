#pragma once
#include "Parameters.h"
#include <array>
#include <vector>
#include <optional>

namespace ava::modules::chain::dsp {
class MsbalProcessor final {
public:
void prepare(double) {} void reset() noexcept {} void setParameters(const ava::modules::msbal::Parameters& p, bool);
void process(double& left,double& right) noexcept;
bool isActive() const noexcept { return enabled; }
private: double midAmount=0.,sideAmount=0.; bool enabled=false;
};
}
