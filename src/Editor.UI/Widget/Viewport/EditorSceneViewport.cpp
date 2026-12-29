#include "EditorSceneViewport.hpp"


using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

EventReply EditorSceneViewport::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	if (state().isFocus() && event_._down == true && event_._key == 'n') {

		markAsPending(true, true);
		return EventResponse::eConsumed;
	}

	return Viewport::invokeOnKeyDown(event_);
}
