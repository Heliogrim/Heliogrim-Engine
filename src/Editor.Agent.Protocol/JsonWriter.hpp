#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::agent {
	/** Writes one JSON document on one line; the caller keeps the nesting valid. */
	class JsonWriter {
	public:
		using this_type = JsonWriter;

	private:
		String _out;
		bool _separate = false;

	public:
		void beginObject();

		void endObject();

		void beginArray();

		void endArray();

		void key(const StringView key_);

		void string(const StringView value_);

		void number(const s64 value_);

		void unsignedNumber(const u64 value_);

		void null();

		[[nodiscard]] String take() noexcept;

	private:
		void value(const StringView raw_);

		void quote(const StringView text_);
	};
}
