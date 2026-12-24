#pragma once

#include "BlockTypes.h"
#include "../listen/Descriptor.h"
#include "../gains/Descriptor.h"
#include "../delay/Descriptor.h"
#include "../phase/Descriptor.h"
#include "../pan/Descriptor.h"
#include "../shear/Descriptor.h"
#include "../msbal/Descriptor.h"
#include "../ort/Descriptor.h"
#include "../rect/Descriptor.h"
#include "../cmb/Descriptor.h"
#include "../fshift/Descriptor.h"
#include "../vspeed/Descriptor.h"
#include "../sibil/Descriptor.h"
#include "../sat/Descriptor.h"
#include "../nst/Descriptor.h"
#include "../declick/Descriptor.h"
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
    ava::modules::msbal::description,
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
