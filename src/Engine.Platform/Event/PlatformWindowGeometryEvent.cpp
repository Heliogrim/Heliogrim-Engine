#include "PlatformWindowGeometryEvent.hpp"

using namespace hg::engine::platform;
using namespace hg;

PlatformWindowGeometryEvent::PlatformWindowGeometryEvent(
	const nmpt<NativeWindow> window_,
	ref<const math::ivec2> offset_,
	ref<const math::ivec2> size_,
	const bool maximized_
) :
	StatelessEvent(),
	window(window_),
	offset(offset_),
	size(size_),
	maximized(maximized_) {}
