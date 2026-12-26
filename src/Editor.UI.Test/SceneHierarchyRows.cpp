#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Heliogrim.Actors;

using namespace hg::engine;
using namespace hg;

namespace service = ::hg::editor::ui::service;

namespace hg::test {
	namespace {
		/* An actor with a root component in a volatile domain. */
		[[nodiscard]] VolatileActor<> spawnRooted();

		/* An actor without components. */
		[[nodiscard]] VolatileActor<> spawnBare();

		[[nodiscard]] ptr<HierarchyComponent> addChild(ptr<HierarchyComponent> parent_, String label_);

		[[nodiscard]] acs::ComponentKey keyOfActor(ref<const VolatileActor<>> actor_);

		[[nodiscard]] std::vector<std::pair<std::string, u32>> shapeOf(ref<const Vector<service::SceneHierarchyRow>> rows_);

		[[nodiscard]] std::vector<service::SceneHierarchyKey> expandedKeys(std::initializer_list<acs::ComponentKey> keys_);
	}

	class SceneHierarchyRows : public ::testing::Test {
	protected:
		inline static uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;

		static void SetUpTestSuite() {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
		}

		static void TearDownTestSuite() {
			_engine.reset();
		}

		service::SceneHierarchyRows rows;
	};

	using Shape = std::vector<std::pair<std::string, u32>>;

	TEST_F(SceneHierarchyRows, CollapsedShowsOnlyActors) {
		const auto first = spawnRooted();
		const auto second = spawnBare();
		first->setLabel({ .text = "First" });
		second->setLabel({ .text = "Second" });

		const ptr<Actor> actors[] { second.get(), first.get() };
		const auto& result = rows.collect(actors, {}, {});

		ASSERT_EQ(shapeOf(result), (Shape { { "First", 0u }, { "Second", 0u } }));
		EXPECT_TRUE(result[0].hasChildren);
		EXPECT_FALSE(result[1].hasChildren);
		EXPECT_FALSE(result[0].expanded);
		EXPECT_FALSE(result[0].selected);
		EXPECT_EQ(result[0].key, keyOfActor(first));
	}

	TEST_F(SceneHierarchyRows, ExpandedShowsTheTreeInOrder) {
		const auto actor = spawnRooted();
		actor->setLabel({ .text = "Actor" });
		auto* const root = std::addressof(actor->getRootComponent().value());
		root->setLabel({ .text = "Root" });

		/* The removal moves B in front of A in the component set. */
		auto* const removed = addChild(root, "Removed");
		auto* const childA = addChild(root, "A");
		::hg::discard = addChild(childA, "A.1");
		::hg::discard = addChild(root, "B");
		actor->destroyComponent(*removed);

		const ptr<Actor> actors[] { actor.get() };
		const auto expanded = expandedKeys(
			{
				keyOfActor(actor),
				service::keyOf(nmpt<const HierarchyComponent> { root }),
				service::keyOf(nmpt<const HierarchyComponent> { childA })
			}
		);
		const auto& result = rows.collect(actors, expanded, {});

		ASSERT_EQ(shapeOf(result), (Shape { { "Actor", 0u }, { "Root", 1u }, { "A", 2u }, { "A.1", 3u }, { "B", 2u } }));
		EXPECT_TRUE(result[1].expanded);
		EXPECT_TRUE(result[2].hasChildren);
		EXPECT_FALSE(result[3].hasChildren);
		EXPECT_FALSE(result[4].hasChildren);
		EXPECT_EQ(result[2].key, service::keyOf(nmpt<const HierarchyComponent> { childA }));
	}

	TEST_F(SceneHierarchyRows, CollapsedParentHidesExpandedChildren) {
		const auto actor = spawnRooted();
		actor->setLabel({ .text = "Actor" });
		auto* const root = std::addressof(actor->getRootComponent().value());
		root->setLabel({ .text = "Root" });
		auto* const child = addChild(root, "Child");
		::hg::discard = addChild(child, "Grandchild");

		const ptr<Actor> actors[] { actor.get() };
		const auto expanded = expandedKeys({ keyOfActor(actor), service::keyOf(nmpt<const HierarchyComponent> { child }) });

		EXPECT_EQ(shapeOf(rows.collect(actors, expanded, {})), (Shape { { "Actor", 0u }, { "Root", 1u } }));
	}

	TEST_F(SceneHierarchyRows, ExpandingAgainResetsTheReusedRows) {
		const auto first = spawnRooted();
		const auto second = spawnBare();
		first->setLabel({ .text = "First" });
		second->setLabel({ .text = "Second" });
		first->getRootComponent().value().setLabel({ .text = "Root" });

		const ptr<Actor> actors[] { first.get(), second.get() };
		const auto expanded = expandedKeys({ keyOfActor(first) });
		const auto selected = keyOfActor(second);

		for (auto i = 0; i < 2; ++i) {
			/* The second row holds the root when expanded and the selected actor when collapsed. */
			const auto& open = rows.collect(actors, expanded, selected);
			ASSERT_EQ(shapeOf(open), (Shape { { "First", 0u }, { "Root", 1u }, { "Second", 0u } }));
			EXPECT_TRUE(open[0].expanded);
			EXPECT_FALSE(open[1].selected);
			EXPECT_FALSE(open[1].hasChildren);
			EXPECT_TRUE(open[2].selected);

			const auto& closed = rows.collect(actors, {}, selected);
			ASSERT_EQ(shapeOf(closed), (Shape { { "First", 0u }, { "Second", 0u } }));
			EXPECT_FALSE(closed[0].expanded);
			EXPECT_TRUE(closed[1].selected);
		}
	}

	TEST_F(SceneHierarchyRows, OrderSurvivesARemoval) {
		auto first = spawnBare();
		const auto second = spawnBare();
		const auto third = spawnBare();
		first->setLabel({ .text = "First" });
		second->setLabel({ .text = "Second" });
		third->setLabel({ .text = "Third" });

		const ptr<Actor> before[] { first.get(), second.get(), third.get() };
		EXPECT_EQ(shapeOf(rows.collect(before, {}, {})), (Shape { { "First", 0u }, { "Second", 0u }, { "Third", 0u } }));

		first.reset();
		const ptr<Actor> after[] { third.get(), second.get() };
		EXPECT_EQ(shapeOf(rows.collect(after, {}, {})), (Shape { { "Second", 0u }, { "Third", 0u } }));
	}

	TEST_F(SceneHierarchyRows, LabelsAndFallbacks) {
		const auto actor = spawnRooted();
		auto* const root = std::addressof(actor->getRootComponent().value());

		const ptr<Actor> actors[] { actor.get() };
		const auto expanded = expandedKeys({ keyOfActor(actor) });

		const auto guid = actor->guid();
		const auto actorFallback = std::format("Actor << {}-{}-{}-{} >>", guid.pre, guid.c0, guid.c1, guid.post);
		const auto componentFallback = std::format("Component << {} >>", root->getTypeId().data);
		EXPECT_EQ(shapeOf(rows.collect(actors, expanded, {})), (Shape { { actorFallback, 0u }, { componentFallback, 1u } }));

		actor->setLabel({ .text = "Named" });
		root->setLabel({ .text = "Root" });
		EXPECT_EQ(shapeOf(rows.collect(actors, expanded, {})), (Shape { { "Named", 0u }, { "Root", 1u } }));

		actor->setLabel({});
		root->setLabel({});
		EXPECT_EQ(shapeOf(rows.collect(actors, expanded, {})), (Shape { { actorFallback, 0u }, { componentFallback, 1u } }));
	}

	TEST_F(SceneHierarchyRows, SelectedFlagIgnoresTheLocation) {
		const auto actor = spawnRooted();
		const ptr<Actor> actors[] { actor.get() };
		const auto expanded = expandedKeys({ keyOfActor(actor) });

		auto selected = service::keyOf(nmpt<const HierarchyComponent> { std::addressof(actor->getRootComponent().value()) });
		selected.owner = {};
		ASSERT_NE(selected.owner, keyOfActor(actor).owner);

		const auto& result = rows.collect(actors, expanded, selected);

		ASSERT_EQ(result.size(), 2u);
		EXPECT_FALSE(result[0].selected);
		EXPECT_TRUE(result[1].selected);
	}

	TEST_F(SceneHierarchyRows, SteadyCollectAllocatesNothing) {
		#if !defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "needs HG_ALLOC_GATE";
		#else
		auto owned = std::vector<VolatileActor<>> {};
		auto actors = std::vector<ptr<Actor>> {};
		auto expanded = std::vector<service::SceneHierarchyKey> {};
		for (auto i = 0; i < 50; ++i) {
			const auto& actor = owned.emplace_back(spawnRooted());
			auto* const root = std::addressof(actor->getRootComponent().value());
			::hg::discard = addChild(root, {});

			actors.push_back(actor.get());
			expanded.push_back(service::hierarchyKeyOf(keyOfActor(actor)));
			expanded.push_back(service::hierarchyKeyOf(service::keyOf(nmpt<const HierarchyComponent> { root })));
		}
		std::ranges::sort(expanded);
		/* Longer than the small buffer of a string. */
		owned.front()->setLabel({ .text = "A label which does not fit into the small buffer of a string" });

		ASSERT_EQ(rows.collect(actors, expanded, {}).size(), 150u);

		const auto before = allocations();
		for (auto i = 0; i < 9; ++i) {
			::hg::discard = rows.collect(actors, expanded, {});
		}

		EXPECT_EQ(allocations() - before, 0u);
		#endif
	}

	/**/

	namespace {
		VolatileActor<> spawnRooted() {
			auto& registry = *ActorModule::get()->getRegistry();
			auto created = CreateActor();
			::hg::discard = created->addComponent<HierarchyComponent>();

			auto* moved = registry.moveActor(created.release(), registry.acquireDomain());
			return VolatileActor<> { std::move(moved) };
		}

		VolatileActor<> spawnBare() {
			auto& registry = *ActorModule::get()->getRegistry();
			auto created = CreateActor();

			auto* moved = registry.moveActor(created.release(), registry.acquireDomain());
			return VolatileActor<> { std::move(moved) };
		}

		ptr<HierarchyComponent> addChild(ptr<HierarchyComponent> parent_, String label_) {
			auto* const child = std::addressof(parent_->getOwner()->addComponent<HierarchyComponent>({ .parent = Some(*parent_) }).value());
			child->setLabel({ .text = std::move(label_) });
			return child;
		}

		acs::ComponentKey keyOfActor(ref<const VolatileActor<>> actor_) {
			return service::keyOf(nmpt<const Actor> { actor_.get() });
		}

		std::vector<std::pair<std::string, u32>> shapeOf(ref<const Vector<service::SceneHierarchyRow>> rows_) {
			auto result = std::vector<std::pair<std::string, u32>> {};
			for (const auto& row : rows_) {
				result.emplace_back(row.label, row.depth);
			}
			return result;
		}

		std::vector<service::SceneHierarchyKey> expandedKeys(std::initializer_list<acs::ComponentKey> keys_) {
			auto result = std::vector<service::SceneHierarchyKey> {};
			for (const auto& key : keys_) {
				result.push_back(service::hierarchyKeyOf(key));
			}
			std::ranges::sort(result);
			return result;
		}
	}
}
