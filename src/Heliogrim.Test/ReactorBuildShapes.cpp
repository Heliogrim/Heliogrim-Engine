#include "pch.h"

/**/

#include "ReactorTestActor.hpp"

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;

using namespace ReactorTest;
using namespace hg::engine::acs;
using namespace hg;

TEST(ReactorBuildShapes, DescribeRealClass) {
	const auto& actorClass = ShieldedActor::actorClass();
	const auto owned = describeShape(actorClass);
	const auto entries = actorClass.entries();
	const auto types = actorClass.entryTypes();
	EXPECT_EQ(owned.shape, &actorClass);
	ASSERT_EQ(owned.entries.size(), entries.size());
	auto vitals = 0uz, shield = 0uz;
	for (auto i = 0uz; i < entries.size(); ++i) {
		EXPECT_EQ(owned.entries[i].offset, entries[i].offset);
		EXPECT_EQ(owned.entries[i].tag, types[entries[i].typeIndex].tag);
		vitals += owned.entries[i].tag == ::hg::engine::acs::ComponentTag::of<Vitals>();
		shield += owned.entries[i].tag == ::hg::engine::acs::ComponentTag::of<Shield>();
	}
	EXPECT_EQ(vitals, 1uz);
	EXPECT_EQ(shield, 1uz);
	EXPECT_EQ(owned.view().entries.size(), entries.size());
}
