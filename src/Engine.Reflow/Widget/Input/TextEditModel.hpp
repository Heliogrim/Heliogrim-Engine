#pragma once

#include "../../Event/KeyboardEvent.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	enum class TextEditMove : u8 {
		eCharLeft,
		eCharRight,
		eWordLeft,
		eWordRight,
		eLineStart,
		eLineEnd
	};

	enum class TextEditKeyAction : u8 {
		eUnhandled,
		eEdited,
		eMoved,
		eCopy,
		eCut,
		ePaste,
		eCommit,
		eCancel,
		eSwallowed
	};

	struct TextEditMarks {
		String::size_type caret;
		String::size_type anchor;
	};

	/** Single-line edit state; caret and anchor are byte offsets on decodeUtf8 boundaries. */
	class TextEditModel {
	public:
		using filter_type = std::function<bool(u32 codePoint_)>;

	private:
		struct Snapshot {
			String text;
			TextEditMarks marks;
		};

	private:
		String _text;
		TextEditMarks _marks {};
		String _composition;

		filter_type _filter;
		String::size_type _maxCodePoints = String::npos;

		Vector<Snapshot> _undo;
		Vector<Snapshot> _redo;
		/** Set while the last change was a single-code-point insert, so the next one joins its undo step. */
		bool _typing = false;

	private:
		void pushUndo();

		void replace(const String::size_type begin_, const String::size_type end_, const StringView utf8_);

		bool restore(ref<Vector<Snapshot>> from_, ref<Vector<Snapshot>> to_);

		[[nodiscard]] String::size_type snap(const String::size_type byte_) const noexcept;

		[[nodiscard]] String::size_type target(const TextEditMove move_) const noexcept;

	public:
		/** Caret to end; clears selection, composition and undo. */
		void reset(const StringView text_);

		/** Drops undo and redo; text and selection stay. */
		void forgetHistory() noexcept;

		void setFilter(mref<filter_type> filter_);

		void setMaxCodePoints(const String::size_type max_);

		/** Replaces the selection, dropping filtered code points; false if nothing changed. */
		bool insert(const StringView utf8_);

		/** Deletes the selection, else the range to move_. */
		bool erase(const TextEditMove move_);

		void move(const TextEditMove move_, const bool extend_);

		/** Snaps down to a boundary. */
		void setCaret(const String::size_type byte_, const bool extend_);

		void selectAll();

		void setComposition(const StringView utf8_);

		bool undo();

		bool redo();

		[[nodiscard]] StringView text() const noexcept;

		[[nodiscard]] TextEditMarks marks() const noexcept;

		[[nodiscard]] bool hasSelection() const noexcept;

		[[nodiscard]] StringView selectedText() const noexcept;

		[[nodiscard]] StringView composition() const noexcept;

		/** text() with composition() spliced in at the caret; what the field shows. */
		[[nodiscard]] String displayText() const;
	};

	/** Pure key mapping; performs edits and moves, reports clipboard and commit actions to the caller. */
	[[nodiscard]] extern TextEditKeyAction applyTextEditKey(ref<TextEditModel> model_, ref<const KeyboardEvent> event_);
}
