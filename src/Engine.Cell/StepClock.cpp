module Engine.Cell;

import std;

using namespace hg::engine::cell;
using namespace hg;

std::chrono::nanoseconds SteadyStepClock::now() const noexcept {
	return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch());
}
