#include "ImportSettings.hpp"

import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg;

SettingValue ImportSettings::get(ref<const SettingsSchema> schema_, const StringView id_) const {

	const auto found = values.find(String { id_ });
	if (found != values.end()) {
		return found->second;
	}

	for (const auto& field : schema_.fields) {
		if (field.id == id_) {
			return field.defaultValue;
		}
	}
	return SettingValue { false };
}

ImportSettings ImportSettings::diffAgainst(ref<const SettingsSchema> schema_) const {

	auto result = ImportSettings {};
	for (const auto& [id, value] : values) {
		for (const auto& field : schema_.fields) {
			if (field.id == id && field.defaultValue != value) {
				result.values.insert_or_assign(id, value);
				break;
			}
		}
	}
	return result;
}
