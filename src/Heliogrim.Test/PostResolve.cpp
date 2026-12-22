#include "pch.h"

/**/

#include "PostResolveTypes.hpp"
#include "SpawnEngine.hpp"

import Engine.ACS;
import Engine.Common;
import Heliogrim;
import Heliogrim.Actors;

using namespace HeliogrimApi;

static_assert(not ::hg::engine::acs::archetype_needs_resolve_v<CameraActor>);
static_assert(not ::hg::engine::acs::archetype_needs_resolve_v<DirectionalLightActor>);
static_assert(not ::hg::engine::acs::archetype_needs_resolve_v<PointLightActor>);
static_assert(not ::hg::engine::acs::needs_resolve_v<HierarchyComponent>);
static_assert(not ::hg::engine::acs::needs_resolve_v<CameraComponent>);
static_assert(not ::hg::engine::acs::needs_resolve_v<DirectionalLightComponent>);
static_assert(not ::hg::engine::acs::needs_resolve_v<PointLightComponent>);
// Positive control: the traits above can be true.
static_assert(::hg::engine::acs::archetype_needs_resolve_v<RefLinkActor>);

namespace hg::test {
	class PostResolve :
		public ::testing::Test {
	protected:
		uptr<test_engine::SpawnEngine> _engine = make_uptr<test_engine::SpawnEngine>();
	};

	TEST_F(PostResolve, StrictArchetypeHasNoResolveOp) {
		EXPECT_EQ(CameraActor::actorClass().ops().resolveLayout, nullptr);
		EXPECT_EQ(DirectionalLightActor::actorClass().ops().resolveLayout, nullptr);
		EXPECT_EQ(PointLightActor::actorClass().ops().resolveLayout, nullptr);
		EXPECT_NE(StaticGeometryActor::actorClass().ops().resolveLayout, nullptr);
		EXPECT_NE(RefLinkActor::actorClass().ops().resolveLayout, nullptr);
	}
}
