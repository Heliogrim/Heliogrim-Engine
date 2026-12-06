#pragma once

#include "Translator.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::import {
	class TranslatorRegistry {
	private:
		Vector<uptr<Translator>> _translators;

	public:
		void add(uptr<Translator> translator_);

		/** Case-insensitive, the leading dot is optional. */
		[[nodiscard]] nmpt<const Translator> byExtension(const StringView ext_) const;

		[[nodiscard]] nmpt<const Translator> byId(const StringView id_) const;
	};
}
