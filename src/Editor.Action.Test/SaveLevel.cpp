#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>

import Editor.Action;
import Editor.Scene.Actions;
import Engine.Common;
import Engine.Level;
import std;

using namespace hg::editor::scene::actions;
using namespace hg::editor;
using namespace hg;

namespace hg::test {
	namespace {
		[[nodiscard]] Arci<engine::core::Level> refusedLevel(const u32 tag_) {
			auto level = Arci<engine::core::Level>::create(LevelGuid { tag_, 2u, 3u, 4uLL });
			level->markUnknownData();
			return level;
		}
	}

	TEST(SaveLevel, RefusedSaveReportsError) {
		auto action = SaveLevel { refusedLevel(1u) };
		const auto result = action.apply();

		ASSERT_FALSE(result.has_value());
		EXPECT_NE(std::string_view { result.error().what() }.find("Refused to save level"), std::string_view::npos);
		EXPECT_NE(std::string_view { result.error().what() }.find("saving would drop"), std::string_view::npos);
		EXPECT_TRUE(action.revoke().has_value());
		EXPECT_FALSE(action.isRunning());
	}

	TEST(SaveLevel, NullLevelReportsError) {
		auto action = SaveLevel { Arci<engine::core::Level> {} };
		const auto result = action.apply();

		ASSERT_FALSE(result.has_value());
		EXPECT_NE(std::string_view { result.error().what() }.find("no level given"), std::string_view::npos);
		EXPECT_FALSE(action.isRunning());
	}

	TEST(SaveAllLevels, ClaimsEveryLevel) {
		auto levels = Vector<Arci<engine::core::Level>> {};
		levels.emplace_back(refusedLevel(1u));
		levels.emplace_back(refusedLevel(2u));
		auto expected = Vector<ActionClaim> {};
		for (const auto& level : levels) {
			SaveLevel { clone(level) }.claims(expected);
		}

		const auto action = SaveAllLevels { ::hg::move(levels) };
		auto claims = Vector<ActionClaim> {};
		action.claims(claims);

		ASSERT_EQ(claims.size(), expected.size());
		EXPECT_EQ(claims.size(), 4uz);
		for (auto i = 0uz; i < claims.size(); ++i) {
			EXPECT_EQ(claims[i].key, expected[i].key);
		}
	}

	TEST(SaveAllLevels, FailureReportsError) {
		auto levels = Vector<Arci<engine::core::Level>> {};
		levels.emplace_back(refusedLevel(0xABCu));
		levels.emplace_back(refusedLevel(0xDEFu));
		auto action = SaveAllLevels { ::hg::move(levels) };
		const auto result = action.apply();

		ASSERT_FALSE(result.has_value());
		EXPECT_NE(std::string_view { result.error().what() }.find(encodeGuid4228(Guid { 0xABCu, 2u, 3u, 4uLL })), std::string_view::npos);
		// Both parts were attempted: the joined error names each level.
		EXPECT_NE(std::string_view { result.error().what() }.find(encodeGuid4228(Guid { 0xDEFu, 2u, 3u, 4uLL })), std::string_view::npos);
		EXPECT_EQ(action.parts().size(), 2uz);
	}
}
