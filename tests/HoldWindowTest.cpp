#include "../source/modules/dyn/HoldWindow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <initializer_list>
#include <random>

int main()
{
    std::mt19937 random(221);
    for (const int sampleRate : { 1, 2, 30, 480 })
    for (int trial = 0; trial < 125; ++trial)
    {
        dyn::dsp::HoldWindow window;
        window.prepare(double(sampleRate), 1.0);
        std::size_t capacity = 1;
        while (capacity < std::size_t(sampleRate + 2)) capacity *= 2;
        std::deque<float> history;
        for (int sample = 0; sample < 1200; ++sample)
        {
            // A strictly decreasing signal fills the monotone ring to capacity.
            const auto value = trial == 0 ? float(10000 - sample) : float(random() % 10000) / 1000.0f;
            const auto hold = 1 + int(random() % sampleRate);
            const auto actual = window.process(value, hold);
            history.push_back(value);
            if (history.size() > capacity) history.pop_front();
            const auto length = std::min(history.size(), std::size_t(hold + 1));
            const auto expected = *std::max_element(history.end() - length, history.end());
            if (std::abs(actual - expected) > 1.0e-5)
            {
                std::fprintf(stderr, "HOLD mismatch: trial=%d sample=%d hold=%d actual=%g expected=%g\n",
                             trial, sample, hold, actual, double(expected));
                return 1;
            }
        }
    }
    return 0;
}
