#include "pch.h"

/**/

#include <Editor.UI.Init/EditorInit.hpp>
#include <Engine.Common/__macro.hpp>

import Engine.Common;
import Engine.Config;
import Engine.Config.Providers;
import std;

using namespace hg;

namespace hg::test {
	TEST(ProjectBasePath, ReadsUtf8Value) {
		auto cfg = engine::Config {};
		const auto& prov = cfg.registerProvider(make_uptr<engine::cfg::SystemProvider>());

		auto text = Utf8String { u8"projects/demo" };
		ASSERT_TRUE(cfg.init(engine::cfg::ProjectConfigProperty::eLocalBasePath, ::hg::move(text), query_provider_id(prov)).has_value());

		const auto path = editor::ui::readProjectBasePath(cfg);
		ASSERT_TRUE(path.has_value());
		EXPECT_EQ(*path, std::filesystem::path { "projects/demo" });
	}

	TEST(ProjectBasePath, AbsentIsNone) {
		auto cfg = engine::Config {};
		cfg.registerProvider(make_uptr<engine::cfg::SystemProvider>());

		EXPECT_FALSE(editor::ui::readProjectBasePath(cfg).has_value());
	}
}
