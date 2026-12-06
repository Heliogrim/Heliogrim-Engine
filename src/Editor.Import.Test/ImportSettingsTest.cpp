#include "pch.h"

/**/

import Editor.Import;
import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace ImportSettingsModule {
	namespace {
		SettingsSchema schema() {
			auto s = SettingsSchema {};
			s.fields.push_back(Field { .id = "scale", .type = FieldType::eFloatRange, .defaultValue = SettingValue { 1.0 } });
			s.fields.push_back(Field { .id = "merge", .type = FieldType::eBool, .defaultValue = SettingValue { true } });
			return s;
		}
	}

	TEST(ImportSettings, MissingFieldReadsDefault) {
		const auto s = schema();
		const auto settings = ImportSettings {};
		EXPECT_EQ(settings.get(s, "scale").as<f64>(), 1.0);
		EXPECT_TRUE(settings.get(s, "merge").as<bool>());
	}

	TEST(ImportSettings, DiffDropsDefaults) {
		const auto s = schema();
		auto settings = ImportSettings {};
		settings.values.insert_or_assign("scale", SettingValue { 2.0 });
		settings.values.insert_or_assign("merge", SettingValue { true });

		const auto diff = settings.diffAgainst(s);
		EXPECT_EQ(diff.values.size(), 1uz);
		EXPECT_EQ(diff.values.at("scale").as<f64>(), 2.0);
	}

	TEST(ImportSettings, UnknownIdReadsFalse) {
		const auto s = schema();
		const auto settings = ImportSettings {};
		EXPECT_FALSE(settings.get(s, "undeclared").as<bool>());
	}
}
