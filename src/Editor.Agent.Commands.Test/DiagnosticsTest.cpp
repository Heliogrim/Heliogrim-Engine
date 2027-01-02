#include "pch.h"

/**/

#include <Engine.Common/GuidFormat.hpp>

/**/

#include "ActorFixture.hpp"

import Editor.Agent.Commands;
import Engine.ACS;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Level;
import Engine.Serialization;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	class AgentContentDiagnostics :
		public ActorFixture {};

	TEST_F(AgentContentDiagnostics, AnActorThatRefusesTheSaveIsReported) {

		const auto clean = _level->addActor(spawnActor<>());
		const auto broken = _level->addActor(spawnActor<>());
		broken->markUnknownData();
		const auto content = LoadedContent { SceneScope { { _level.get() } }, {} };
		const auto brokenId = encodeGuid4228(broken->guid());

		const auto entries = collectDiagnostics(content);
		const auto ofBroken = collectDiagnosticsOf(content, brokenId);
		const auto ofClean = collectDiagnosticsOf(content, encodeGuid4228(clean->guid()));

		ASSERT_EQ(entries.size(), 1uLL);
		EXPECT_EQ(entries.front().id, brokenId);
		EXPECT_EQ(entries.front().diagnostic.severity(), diag::Severity::eError);
		ASSERT_NE(entries.front().diagnostic.code(), nullptr);
		EXPECT_EQ(
			diag::formatCode(entries.front().diagnostic.code()->code),
			diag::formatCode(serialization::codes::ser("save-refused").code)
		);
		ASSERT_TRUE(ofBroken.has_value());
		EXPECT_EQ(ofBroken->entries.size(), 1uLL);
		ASSERT_TRUE(ofClean.has_value());
		EXPECT_TRUE(ofClean->entries.empty());
	}

	TEST_F(AgentContentDiagnostics, AnActorWithoutALevelIsNotChecked) {

		const auto detached = spawnActor<>();
		auto content = LoadedContent {};
		content.scene.single = detached.get();

		const auto entries = collectDiagnostics(content);

		ASSERT_EQ(entries.size(), 1uLL);
		EXPECT_EQ(entries.front().id, encodeGuid4228(detached->guid()));
		EXPECT_EQ(entries.front().diagnostic.severity(), diag::Severity::eWarning);
		EXPECT_EQ(entries.front().diagnostic.message(), "the actor is in no level, so it was not checked");
	}
}
