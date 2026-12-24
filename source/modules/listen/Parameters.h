#pragma once
#include <array>

namespace ava::modules::listen {
struct Parameters {
    bool active = true;
    bool listenLc=false,listenRc=false,listenMc=false,listenSc=false,listenLl=false,listenRr=false,listenMsPlus3=false,listenSs=false;
};
}
