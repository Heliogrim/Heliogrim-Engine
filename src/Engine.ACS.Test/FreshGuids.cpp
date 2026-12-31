#include "pch.h"

/**/

import Engine.ACS;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace hg::test {
	TEST(FreshGuids, AssignIsStableAndFresh) {
		auto guids = FreshGuids {};
		const auto actor = generate_actor_guid();
		const auto component = generate_component_guid();

		const auto freshActor = guids.assign(actor);
		const auto freshComponent = guids.assign(component);

		EXPECT_NE(freshActor, actor);
		EXPECT_NE(freshActor, invalid_actor_guid);
		EXPECT_EQ(guids.assign(actor), freshActor);
		EXPECT_EQ(guids.find(actor).value(), freshActor);

		EXPECT_NE(freshComponent, component);
		EXPECT_NE(freshComponent, invalid_component_guid);
		EXPECT_EQ(guids.assign(component), freshComponent);
		EXPECT_EQ(guids.find(component).value(), freshComponent);
	}

	TEST(FreshGuids, InvalidStaysInvalid) {
		auto guids = FreshGuids {};

		EXPECT_EQ(guids.assign(invalid_actor_guid), invalid_actor_guid);
		EXPECT_EQ(guids.assign(invalid_component_guid), invalid_component_guid);
		EXPECT_FALSE(guids.find(invalid_actor_guid).has_value());
		EXPECT_FALSE(guids.find(invalid_component_guid).has_value());
	}

	TEST(FreshGuids, UnknownGuidIsNotFound) {
		auto guids = FreshGuids {};
		std::ignore = guids.assign(generate_actor_guid());

		EXPECT_FALSE(guids.find(generate_actor_guid()).has_value());
		EXPECT_FALSE(guids.find(generate_component_guid()).has_value());
	}
}
