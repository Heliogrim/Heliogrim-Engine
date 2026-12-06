#pragma once

#include "SettingsSchema.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::import {
	struct ImportSettings {
		DenseMap<String, SettingValue> values;

		/**
		 * A missing value reads the schema default; an id the schema lacks reads `false`.
		 */
		[[nodiscard]] SettingValue get(ref<const SettingsSchema> schema_, const StringView id_) const;

		/**
		 * Keeps only the values that differ from the schema default (the frost dot).
		 */
		[[nodiscard]] ImportSettings diffAgainst(ref<const SettingsSchema> schema_) const;
		[[nodiscard]] bool operator==(ref<const ImportSettings>) const = default;
	};
}
