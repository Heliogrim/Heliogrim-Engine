#include "TextEditModel.hpp"

#include <Engine.Common/String/Utf8String.hpp>

import Engine.Common;
import Engine.Input;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	constexpr auto undoCapacity = 64uz;

	[[nodiscard]] bool isWordCodePoint(const u32 codePoint_) noexcept;

	[[nodiscard]] bool isWordAt(const StringView text_, const String::size_type offset_) noexcept;

	[[nodiscard]] String::size_type countCodePoints(const StringView text_) noexcept;
}

void TextEditModel::reset(const StringView text_) {
	_text = text_;
	_marks = { _text.size(), _text.size() };
	_composition.clear();

	forgetHistory();
}

void TextEditModel::forgetHistory() noexcept {
	_undo.clear();
	_redo.clear();
	_typing = false;
}

void TextEditModel::setFilter(mref<filter_type> filter_) {
	_filter = std::move(filter_);
}

void TextEditModel::setMaxCodePoints(const String::size_type max_) {
	_maxCodePoints = max_;
}

bool TextEditModel::insert(const StringView utf8_) {
	_composition.clear();

	const auto [begin, end] = std::minmax(_marks.caret, _marks.anchor);
	const auto kept = countCodePoints(_text) - countCodePoints(selectedText());
	const auto room = _maxCodePoints > kept ? _maxCodePoints - kept : 0uz;

	auto accepted = String {};
	auto count = String::size_type {};
	for (auto offset = String::size_type {}; offset < utf8_.size() && count < room;) {
		const auto start = offset;
		const auto codePoint = decodeUtf8(utf8_, offset);

		if (_filter && not _filter(codePoint)) {
			continue;
		}

		accepted.append(utf8_.substr(start, offset - start));
		++count;
	}

	if (accepted.empty()) {
		return false;
	}

	const auto single = count == 1uz;
	if (not (_typing && single && not hasSelection())) {
		pushUndo();
	}

	replace(begin, end, accepted);
	_typing = single;
	return true;
}

bool TextEditModel::erase(const TextEditMove move_) {
	const auto other = hasSelection() ? _marks.anchor : target(move_);
	const auto [begin, end] = std::minmax(_marks.caret, other);
	if (begin == end) {
		return false;
	}

	pushUndo();
	replace(begin, end, StringView {});
	_typing = false;
	return true;
}

void TextEditModel::move(const TextEditMove move_, const bool extend_) {
	const auto [begin, end] = std::minmax(_marks.caret, _marks.anchor);

	// A plain char step collapses a selection onto its edge
	if (not extend_ && hasSelection() && move_ == TextEditMove::eCharLeft) {
		setCaret(begin, false);
		return;
	}

	if (not extend_ && hasSelection() && move_ == TextEditMove::eCharRight) {
		setCaret(end, false);
		return;
	}

	setCaret(target(move_), extend_);
}

void TextEditModel::setCaret(const String::size_type byte_, const bool extend_) {
	_marks.caret = snap(byte_);
	if (not extend_) {
		_marks.anchor = _marks.caret;
	}

	_typing = false;
}

void TextEditModel::selectAll() {
	_marks = { _text.size(), 0uz };
	_typing = false;
}

void TextEditModel::setComposition(const StringView utf8_) {
	_composition = utf8_;
}

bool TextEditModel::undo() {
	return restore(_undo, _redo);
}

bool TextEditModel::redo() {
	return restore(_redo, _undo);
}

StringView TextEditModel::text() const noexcept {
	return _text;
}

TextEditMarks TextEditModel::marks() const noexcept {
	return _marks;
}

bool TextEditModel::hasSelection() const noexcept {
	return _marks.caret != _marks.anchor;
}

StringView TextEditModel::selectedText() const noexcept {
	const auto [begin, end] = std::minmax(_marks.caret, _marks.anchor);
	return StringView { _text.data() + begin, end - begin };
}

StringView TextEditModel::composition() const noexcept {
	return _composition;
}

String TextEditModel::displayText() const {
	auto result = _text;
	result.insert(_marks.caret, _composition);
	return result;
}

TextEditKeyAction hg::engine::reflow::applyTextEditKey(
	ref<TextEditModel> model_,
	ref<const KeyboardEvent> event_
) {
	namespace key = input::key;
	namespace mod = input::mod;

	// Alt chords (AltGr included) belong to shortcuts or to text input
	if (not event_._down || (event_._modifier & mod::alt) != 0u) {
		return TextEditKeyAction::eUnhandled;
	}

	const auto ctrl = (event_._modifier & mod::ctrl) != 0u;
	const auto shift = (event_._modifier & mod::shift) != 0u;
	const auto code = key::lowerKey(event_._key);

	const auto moved = [&](const TextEditMove move_) {
		model_.move(move_, shift);
		return TextEditKeyAction::eMoved;
	};
	const auto edited = [](const bool changed_) {
		return changed_ ? TextEditKeyAction::eEdited : TextEditKeyAction::eSwallowed;
	};

	switch (code) {
		case key::left: return moved(ctrl ? TextEditMove::eWordLeft : TextEditMove::eCharLeft);
		case key::right: return moved(ctrl ? TextEditMove::eWordRight : TextEditMove::eCharRight);
		case key::home: return moved(TextEditMove::eLineStart);
		case key::end: return moved(TextEditMove::eLineEnd);
		case key::backspace: return edited(model_.erase(ctrl ? TextEditMove::eWordLeft : TextEditMove::eCharLeft));
		case key::del: return edited(model_.erase(ctrl ? TextEditMove::eWordRight : TextEditMove::eCharRight));
		case key::enter:
		case key::kpEnter: return TextEditKeyAction::eCommit;
		case key::escape: return TextEditKeyAction::eCancel;
		default: break;
	}

	if (not ctrl) {
		// Printable keys arrive again as text input; scancode keycodes (keypad aside) lie above the Unicode range.
		// SDL reports keypad digits and period as keypad keys even with NumLock off, where they type nothing.
		const auto numLock = (event_._modifier & mod::num) != 0u;
		const auto printable = (code >= key::space && code <= 0x10FFFFu) ||
			(code >= key::kpDivide && code <= key::kpPlus) || code == key::kpEquals ||
			(numLock && code >= key::kp1 && code <= key::kpPeriod);
		return printable ? TextEditKeyAction::eSwallowed : TextEditKeyAction::eUnhandled;
	}

	if (code == key::z) {
		return edited(shift ? model_.redo() : model_.undo());
	}

	if (shift) {
		return TextEditKeyAction::eUnhandled;
	}

	switch (code) {
		case key::a:
			model_.selectAll();
			return TextEditKeyAction::eMoved;
		case key::c: return TextEditKeyAction::eCopy;
		case key::x: return TextEditKeyAction::eCut;
		case key::v: return TextEditKeyAction::ePaste;
		case key::y: return edited(model_.redo());
		default: return TextEditKeyAction::eUnhandled;
	}
}

void TextEditModel::pushUndo() {
	if (_undo.size() == undoCapacity) {
		_undo.erase(_undo.begin());
	}

	_undo.push_back(Snapshot { _text, _marks });
	_redo.clear();
}

void TextEditModel::replace(const String::size_type begin_, const String::size_type end_, const StringView utf8_) {
	_text.replace(begin_, end_ - begin_, utf8_);

	// Invalid bytes can merge with their neighbours, so the edit point is snapped again
	const auto caret = snap(begin_ + utf8_.size());
	_marks = { caret, caret };
}

bool TextEditModel::restore(ref<Vector<Snapshot>> from_, ref<Vector<Snapshot>> to_) {
	if (from_.empty()) {
		return false;
	}

	to_.push_back(Snapshot { std::move(_text), _marks });
	_text = std::move(from_.back().text);
	_marks = from_.back().marks;
	from_.pop_back();

	_typing = false;
	return true;
}

String::size_type TextEditModel::snap(const String::size_type byte_) const noexcept {
	return byte_ >= _text.size() ? _text.size() : prevUtf8Boundary(_text, byte_ + 1uz);
}

String::size_type TextEditModel::target(const TextEditMove move_) const noexcept {
	const auto text = StringView { _text };
	auto offset = _marks.caret;

	switch (move_) {
		case TextEditMove::eCharLeft: {
			return prevUtf8Boundary(text, offset);
		}
		case TextEditMove::eCharRight: {
			return nextUtf8Boundary(text, offset);
		}
		case TextEditMove::eWordLeft: {
			while (offset > 0uz && not isWordAt(text, prevUtf8Boundary(text, offset))) {
				offset = prevUtf8Boundary(text, offset);
			}

			while (offset > 0uz && isWordAt(text, prevUtf8Boundary(text, offset))) {
				offset = prevUtf8Boundary(text, offset);
			}

			return offset;
		}
		case TextEditMove::eWordRight: {
			while (offset < text.size() && not isWordAt(text, offset)) {
				offset = nextUtf8Boundary(text, offset);
			}

			while (offset < text.size() && isWordAt(text, offset)) {
				offset = nextUtf8Boundary(text, offset);
			}

			return offset;
		}
		case TextEditMove::eLineStart: {
			return 0uz;
		}
		case TextEditMove::eLineEnd: {
			return text.size();
		}
	}

	return offset;
}

/**/

namespace {
	// shortcut: every non-ASCII code point counts as a word character, use Unicode classes once non-ASCII punctuation matters
	bool isWordCodePoint(const u32 codePoint_) noexcept {
		return codePoint_ >= 0x80u ||
			codePoint_ == '_' ||
			(codePoint_ >= '0' && codePoint_ <= '9') ||
			(codePoint_ >= 'a' && codePoint_ <= 'z') ||
			(codePoint_ >= 'A' && codePoint_ <= 'Z');
	}

	bool isWordAt(const StringView text_, const String::size_type offset_) noexcept {
		auto offset = offset_;
		return isWordCodePoint(decodeUtf8(text_, offset));
	}

	String::size_type countCodePoints(const StringView text_) noexcept {
		auto count = String::size_type {};
		for (auto offset = String::size_type {}; offset < text_.size(); offset = nextUtf8Boundary(text_, offset)) {
			++count;
		}

		return count;
	}
}
