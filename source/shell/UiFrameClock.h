#pragma once

#include <JuceHeader.h>
#include <functional>
#include <memory>

namespace ava::ui_frame
{
// Message-thread only. All requests belonging to one top-level component
// share its display clock. A request is consumed once, on the next frame.
void request(juce::Component& component, std::function<void()> callback);

// A cancellable repeating frame request. The callback may stop or destroy
// its own task; a queued request never dereferences a destroyed owner.
class Task final
{
public:
    Task(juce::Component&, std::function<void()>);
    ~Task();
    Task(const Task&) = delete;
    Task& operator=(const Task&) = delete;
    void start();
    void stop() noexcept;
    bool isRunning() const noexcept;
private:
    struct State;
    static void enqueue(const std::shared_ptr<State>&);
    std::shared_ptr<State> state;
};
}
