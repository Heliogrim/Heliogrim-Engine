#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	/** The records of one command. Every cell passes cleanText. */
	class CommandOutput {
	public:
		using this_type = CommandOutput;

	private:
		Vector<String> _columns;
		Vector<Vector<String>> _rows;
		String _next;

	public:
		void setColumns(const std::initializer_list<StringView> columns_);

		/** One cell per column. */
		void addRow(const std::initializer_list<StringView> cells_);

		/** The cursor of the following page; leave unset on the last page. */
		void setNext(const StringView cursor_);

		[[nodiscard]] String toText() const;

		[[nodiscard]] String toJson() const;
	};
}
