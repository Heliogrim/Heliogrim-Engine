#include "TextInputEvent.hpp"

using namespace hg::engine::input::event;
using namespace hg;

TextInputEvent::TextInputEvent(mref<String> text_, const bool composing_) noexcept :
	StatelessEvent(),
	_text(std::move(text_)),
	_composing(composing_) {}
