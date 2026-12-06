#include "TranslatorRegistry.hpp"

import Engine.Asserts;
import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	String normalised(const StringView ext_);
}

void TranslatorRegistry::add(uptr<Translator> translator_) {
	assertd(translator_ != nullptr);
	_translators.push_back(std::move(translator_));
}

nmpt<const Translator> TranslatorRegistry::byExtension(const StringView ext_) const {

	const auto wanted = normalised(ext_);
	for (const auto& translator : _translators) {
		for (const auto& ext : translator->info().extensions) {
			if (normalised(ext) == wanted) {
				return nmpt<const Translator> { translator.get() };
			}
		}
	}
	return nmpt<const Translator> {};
}

nmpt<const Translator> TranslatorRegistry::byId(const StringView id_) const {

	for (const auto& translator : _translators) {
		if (translator->info().id == id_) {
			return nmpt<const Translator> { translator.get() };
		}
	}
	return nmpt<const Translator> {};
}

/**/

namespace {
	String normalised(const StringView ext_) {
		auto result = String { ext_.starts_with('.') ? ext_.substr(1) : ext_ };
		std::ranges::transform(result, result.begin(), [](const char c_) {
			return static_cast<char>(std::tolower(static_cast<unsigned char>(c_)));
		});
		return result;
	}
}
