#include "pch.h"

/**/

#include "RelocationFixture.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import std;

using namespace HeliogrimApi;
using namespace hg::engine::acs;
using namespace hg;

// gtest TEST bodies declare a member function TestBody(), which hides the fixture archetype of that name.
using Body = HeliogrimApi::TestBody;

namespace hg::test {
	namespace {
		class SceneChangeNumbers :
			public Relocation {
		protected:
			[[nodiscard]] ptr<Actor> pooledActor(const DomainId domain_) const {
				return registry().createActor<Actor>(domain_, ActorInitializer { registry() });
			}

			[[nodiscard]] static ref<HierarchyComponent> addChild(const ptr<Actor> actor_, ref<HierarchyComponent> parent_) {
				return *actor_->addComponent<HierarchyComponent>({ .parent = Some<ref<HierarchyComponent>>(parent_) });
			}

			[[nodiscard]] static ref<HierarchyComponent> cameraOf(const ptr<Actor> actor_) {
				return static_cast<ptr<Body>>(actor_)->get<"camera">();
			}

			[[nodiscard]] ChangeNumber now() const noexcept {
				return registry().changes().now();
			}
		};
	}

	TEST_F(SceneChangeNumbers, AddedComponentStartsUnchanged) {
		EXPECT_EQ(cameraOf(_actors[0]).transformChanged(), unchangedAt(ChangeNumber { 1uLL }));
		EXPECT_EQ(cameraOf(_actors[0]).renderChanged(), unchangedAt(ChangeNumber { 1uLL }));
		static_cast<void>(registry().changes().advance());
		auto* const pooled = pooledActor(_domain);

		auto& root = *pooled->addComponent<HierarchyComponent>();
		const auto& child = addChild(pooled, root);

		const auto seen = ChangeNumber { now().value - 1uLL };
		for (const auto* const component : { static_cast<ptr<const HierarchyComponent>>(&root), &child }) {
			EXPECT_EQ(component->transformChanged(), unchangedAt(now()));
			EXPECT_EQ(component->renderChanged(), unchangedAt(now()));
			EXPECT_FALSE(isNewer(component->transformChanged(), seen, now()));
		}
	}
}
