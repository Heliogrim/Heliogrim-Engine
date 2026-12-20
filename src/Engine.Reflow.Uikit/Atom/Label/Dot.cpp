#include "Dot.hpp"

#include "../../UikitComponentNames.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

SharedPtr<uikit::Surface> uikit::makeDot(const Tone tone_) {
	return makeStateSurface(dotKey(tone_));
}
