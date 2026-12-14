#include "UiFrameClock.h"
#include <map>
#include <utility>
#include <vector>

namespace ava::ui_frame
{
namespace
{
class Clock;
using Registry = std::map<juce::Component*, std::shared_ptr<Clock>>;
Registry& clocks()
{
    static Registry registry;
    return registry;
}

class Clock final : private juce::Timer, private juce::ComponentListener,
                    public std::enable_shared_from_this<Clock>
{
public:
    explicit Clock(juce::Component& component)
        : root(&component), lastVBlank(juce::Time::getMillisecondCounterHiRes()),
          attachment(&component, [this](double) { onVBlank(); })
    {
        component.addComponentListener(this);
    }

    ~Clock() override
    {
        stopTimer();
        if (root != nullptr) root->removeComponentListener(this);
    }

    void enqueue(std::function<void()> callback)
    {
        pending.push_back(std::move(callback));
        if (!isTimerRunning())
        {
            // Only a watchdog: normal presentation is driven by VBlank.
            // Some hosts don't deliver VBlank before attachment or while hidden.
            startTimer(16);
        }
    }

private:
    void onVBlank()
    {
        const auto keepAlive = shared_from_this();
        lastVBlank = juce::Time::getMillisecondCounterHiRes();
        dispatch();
    }

    void timerCallback() override
    {
        const auto keepAlive = shared_from_this();
        if (root == nullptr) { stopTimer(); return; }
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (!root->isShowing() || root->getPeer() == nullptr || now - lastVBlank >= 80.0)
            dispatch();
    }

    void dispatch()
    {
        if (dispatching || pending.empty()) return;
        dispatching = true;
        // Callbacks may enqueue new work or delete their own components.
        // New work must wait until the following display frame.
        auto work = std::exchange(pending, {});
        for (auto& callback : work)
        {
            if (root == nullptr) break;
            if (callback) callback();
        }
        dispatching = false;
        if (pending.empty()) stopTimer();
    }

    void componentBeingDeleted(juce::Component& component) override
    {
        const auto keepAlive = shared_from_this();
        component.removeComponentListener(this);
        root = nullptr;
        stopTimer();
        pending.clear();
        clocks().erase(&component);
    }

    juce::Component* root;
    double lastVBlank;
    bool dispatching = false;
    std::vector<std::function<void()>> pending;
    juce::VBlankAttachment attachment;
};
}

void request(juce::Component& component, std::function<void()> callback)
{
    auto* root = component.getTopLevelComponent();
    if (root == nullptr) root = &component;
    auto& clock = clocks()[root];
    if (clock == nullptr) clock = std::make_shared<Clock>(*root);
    clock->enqueue(std::move(callback));
}

struct Task::State
{
    State(juce::Component& component, std::function<void()> cb)
        : owner(&component), callback(std::move(cb)) {}
    juce::Component::SafePointer<juce::Component> owner;
    std::function<void()> callback;
    bool running = false;
    unsigned generation = 0;
};

Task::Task(juce::Component& owner, std::function<void()> callback)
    : state(std::make_shared<State>(owner, std::move(callback))) {}
Task::~Task() { stop(); }
bool Task::isRunning() const noexcept { return state->running; }
void Task::start()
{
    if (state->running) return;
    state->running = true;
    ++state->generation;
    enqueue(state);
}
void Task::stop() noexcept
{
    state->running = false;
    ++state->generation;
}
void Task::enqueue(const std::shared_ptr<State>& current)
{
    if (!current->running || current->owner == nullptr) return;
    request(*current->owner, [weak = std::weak_ptr<State>(current), generation = current->generation]
    {
        const auto task = weak.lock();
        if (task == nullptr || !task->running || task->generation != generation || task->owner == nullptr) return;
        task->callback();
        if (task->running && task->generation == generation) enqueue(task);
    });
}
}
