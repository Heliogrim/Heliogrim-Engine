#include "pch.h"

/**/

#include "TestLog.hpp"

import Editor.Agent;
import Editor.Agent.Commands;
import Engine.Common;
import Engine.Config;
import Engine.Config.Providers;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	constexpr auto asset_path = StringView { "C:/Users/somebody/assets" };
	constexpr auto cache_path = StringView { "C:/Users/somebody/cache" };
	constexpr auto editor_path = StringView { "C:/Users/somebody/editor" };

	void fillEditorPaths(ref<Config> config_);
}

namespace hg::test {
	TEST(AgentSettings, TheEditorPathsAreTheSecretValues) {

		auto config = Config {};
		fillEditorPaths(config);

		const auto secrets = secretValues(settingsTable(), config);

		ASSERT_EQ(secrets.size(), 3uLL);
		for (const auto path : { asset_path, cache_path, editor_path }) {
			EXPECT_NE(std::ranges::find(secrets, String { path }), secrets.end()) << path;
		}
	}

	TEST(AgentSettings, AMissingValueIsUnset) {

		const auto config = Config {};
		auto out = CommandOutput {};

		writeSettings(out, settingsTable(), config, "audio.stft_size", "", 50u);

		const auto text = out.toText();
		EXPECT_NE(text.find("audio.stft_size\tu32\t<unset>"), String::npos) << text;
		EXPECT_EQ(text.find("next: "), String::npos) << text;
	}

	TEST(AgentSettings, PagesTheFilteredNamesByCursor) {

		auto config = Config {};
		fillEditorPaths(config);
		auto first = CommandOutput {};
		auto second = CommandOutput {};

		writeSettings(first, settingsTable(), config, "editor.", "", 1u);
		writeSettings(second, settingsTable(), config, "editor.", "editor.asset_path", 1u);

		const auto firstText = first.toText();
		EXPECT_NE(firstText.find("editor.asset_path\t"), String::npos) << firstText;
		EXPECT_EQ(firstText.find("editor.cache_path"), String::npos) << firstText;
		EXPECT_NE(firstText.find("next: editor.asset_path\n"), String::npos) << firstText;
		EXPECT_EQ(firstText.find("somebody"), String::npos) << firstText;
		const auto secondText = second.toText();
		EXPECT_NE(secondText.find("editor.cache_path\t"), String::npos) << secondText;
		EXPECT_EQ(secondText.find("editor.asset_path"), String::npos) << secondText;
	}

	TEST(AgentSettings, TheLogDropsALineHoldingAnEditorPath) {

		auto config = Config {};
		fillEditorPaths(config);
		const auto file = writeTestLog(
			"agent-log-wiring.log",
			logLine("info", std::format("loading {}/x", cache_path)) + logLine("info", "harmless")
		);
		auto out = CommandOutput {};

		const auto secrets = secretValues(settingsTable(), config);
		ASSERT_TRUE(writeLog(out, file, secrets, {}).has_value());

		const auto text = out.toText();
		EXPECT_EQ(text.find("somebody"), String::npos) << text;
		EXPECT_NE(text.find("harmless"), String::npos) << text;
		EXPECT_NE(text.find("1 lines dropped"), String::npos) << text;
	}
}

/**/

namespace {
	void fillEditorPaths(ref<Config> config_) {
		const auto& provider = config_.registerProvider(make_uptr<cfg::SystemProvider>());
		const auto source = query_provider_id(provider);
		EXPECT_TRUE(config_.init(cfg::EditorConfigProperty::eLocalAssetPath, String { asset_path }, source).has_value());
		EXPECT_TRUE(config_.init(cfg::EditorConfigProperty::eLocalCachePath, String { cache_path }, source).has_value());
		EXPECT_TRUE(config_.init(cfg::EditorConfigProperty::eLocalEditorPath, String { editor_path }, source).has_value());
	}
}
