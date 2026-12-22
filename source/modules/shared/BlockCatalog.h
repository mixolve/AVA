#pragma once

#include "BlockTypes.h"
#include "../lsn/Descriptor.h"
#include "../gn/Descriptor.h"
#include "../dl/Descriptor.h"
#include "../phs/Descriptor.h"
#include "../pan/Descriptor.h"
#include "../shr/Descriptor.h"
#include "../msb/Descriptor.h"
#include "../ort/Descriptor.h"
#include "../rct/Descriptor.h"
#include "../cmb/Descriptor.h"
#include "../sft/Descriptor.h"
#include "../vsd/Descriptor.h"
#include "../sbl/Descriptor.h"
#include "../sat/Descriptor.h"
#include "../nst/Descriptor.h"
#include "../dcl/Descriptor.h"
#include "../lcr/Descriptor.h"
#include "../mts/Descriptor.h"
#include <array>

namespace ava::modules::chain::blocks
{
inline constexpr std::array<Description, count> descriptions {{
    ava::modules::listen::description,
    ava::modules::gain::description,
    ava::modules::delay::description,
    ava::modules::phase::description,
    ava::modules::panorama::description,
    ava::modules::shear::description,
    ava::modules::msb::description,
    ava::modules::ortho::description,
    ava::modules::rect::description,
    ava::modules::comb::description,
    ava::modules::shift::description,
    ava::modules::varispeed::description,
    ava::modules::sibil::description,
    ava::modules::sat::description,
    ava::modules::nst_drop::description,
    ava::modules::declick::description,
    ava::modules::lcr::description,
    ava::modules::mts::description
}};
}
