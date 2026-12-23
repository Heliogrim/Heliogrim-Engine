#include "InputChangeEvent.hpp"

using namespace hg::engine::reflow;
using namespace hg;

InputChangeEvent::InputChangeEvent(ref<const SharedPtr<Widget>> widget_, const InputChangePhase phase_) noexcept :
    target(widget_),
    phase(phase_) {}
