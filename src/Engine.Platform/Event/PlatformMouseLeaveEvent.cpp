#include "PlatformMouseLeaveEvent.hpp"

using namespace hg::engine::platform;
using namespace hg;

PlatformMouseLeaveEvent::PlatformMouseLeaveEvent(const nmpt<NativeWindow> window_) :
	StatelessEvent(),
	window(window_) {}
