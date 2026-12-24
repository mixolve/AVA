#pragma once
#include "BlockTypes.h"
#include "../gains/Order.h"
#include "../listen/Parameters.h"
#include "../gains/Parameters.h"
#include "../delay/Parameters.h"
#include "../phase/Parameters.h"
#include "../pan/Parameters.h"
#include "../shear/Parameters.h"
#include "../msbal/Parameters.h"
#include "../ort/Parameters.h"
#include "../rect/Parameters.h"
#include "../cmb/Parameters.h"
#include "../fshift/Parameters.h"
#include "../vspeed/Parameters.h"
#include "../sibil/Parameters.h"
#include "../sat/Parameters.h"
#include "../declick/Parameters.h"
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
    ava::modules::msbal::Parameters msbal;
    ava::modules::ortho::Parameters ortho;
    ava::modules::rect::Parameters rect;
    ava::modules::comb::Parameters comb;
    ava::modules::shift::Parameters shift;
    ava::modules::varispeed::Parameters varispeed;
    ava::modules::sibil::Parameters sibil;
    ava::modules::sat::Parameters sat;
    ava::modules::sat::Parameters mtsSide; // MTS: SIDE
    ava::modules::declick::Parameters declick;
    ava::modules::lcr::Parameters lcr;
    ava::modules::mts::Parameters mts;
    ava::modules::comb::Parameters staticComb; // MTS, STATIC + LEVEL
    ava::modules::delay::Parameters haas; // MTS, STATIC + PHASE
    ava::modules::phase::Parameters haasShift;
    gain::Order gainOrder = gain::defaultOrder;
};
}
