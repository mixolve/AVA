#pragma once
#include "BlockTypes.h"
#include "../gn/Order.h"
#include "../lsn/Parameters.h"
#include "../gn/Parameters.h"
#include "../dl/Parameters.h"
#include "../phs/Parameters.h"
#include "../pan/Parameters.h"
#include "../shr/Parameters.h"
#include "../msb/Parameters.h"
#include "../ort/Parameters.h"
#include "../rct/Parameters.h"
#include "../cmb/Parameters.h"
#include "../sft/Parameters.h"
#include "../vsd/Parameters.h"
#include "../sbl/Parameters.h"
#include "../sat/Parameters.h"
#include "../dcl/Parameters.h"
#include "../lcr/Parameters.h"
#include "../mts/Parameters.h"

namespace ava::modules::chain::dsp {
struct BlockParameters final {
    ava::modules::listen::Parameters listen;
    ava::modules::gain::Parameters gain;
    ava::modules::delay::Parameters delay;
    ava::modules::phase::Parameters phase;
    ava::modules::panorama::Parameters panorama;
    ava::modules::shear::Parameters shear;
    ava::modules::msb::Parameters msb;
    ava::modules::ortho::Parameters ortho;
    ava::modules::rect::Parameters rect;
    ava::modules::comb::Parameters comb;
    ava::modules::shift::Parameters shift;
    ava::modules::varispeed::Parameters varispeed;
    ava::modules::sibil::Parameters sibil;
    ava::modules::sat::Parameters sat;
    ava::modules::declick::Parameters declick;
    ava::modules::lcr::Parameters lcr;
    ava::modules::mts::Parameters mts;
    ava::modules::comb::Parameters staticComb; // MTS, STATIC + LEVEL
    ava::modules::delay::Parameters haas; // MTS, STATIC + PHASE
    ava::modules::phase::Parameters haasShift;
    ava::modules::sat::Parameters mtsSide; // MTS: SIDE
    gain::Order gainOrder = gain::defaultOrder;
};
}
