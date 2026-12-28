#include "pch.h"

/**/

#include "MockScene.hpp"
#include "SpawnEngine.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Heliogrim;
import std;

using namespace hg;

namespace hg::test {
	class DestroyComponent :
		public ::testing::Test {
	protected:
		uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;
		sptr<engine::core::Universe> _universe;
		ptr<HeliogrimApi::test_engine::RecordingContext> _context = nullptr;

		VolatileActor<> _actor { ptr<Actor> { nullptr } };
		ptr<HierarchyComponent> _root = nullptr;

	protected:
		void SetUp() override {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();

			auto scene = make_uptr<HeliogrimApi::test_engine::MockScene>();
			_context = &scene->context;
			_universe = make_sptr<engine::core::Universe>(
				::hg::move(scene),
				DenseSet<Arci<engine::core::Level>> { engine::core::make_root_like_level() }
			);

			_actor = CreateActor();
			_root = &_actor->addComponent<HierarchyComponent>().value();
			_actor->registerComponents(*_universe, *_context);
		}

		void TearDown() override {
			_actor->unregisterComponents(*_context);
			_actor.reset();
			_universe.reset();
			_engine.reset();
		}

		[[nodiscard]] ptr<HierarchyComponent> addChild(const ptr<HierarchyComponent> parent_) {
			return &_actor->addComponent<HierarchyComponent>({ .parent = Some(*parent_) }).value();
		}
	};

	TEST_F(DestroyComponent, DestroysEveryChild) {
		auto* const mid = addChild(_root);
		::hg::discard = addChild(mid);
		::hg::discard = addChild(mid);
		::hg::discard = addChild(mid);
		auto* const sibling = addChild(_root);
		ASSERT_EQ(_context->live.size(), 6uLL);

		_actor->destroyComponent(*mid);

		EXPECT_EQ(_actor->getComponents().size(), 2uLL);
		EXPECT_EQ(_actor->getRootComponent().address(), _root);
		// Four components left the live set in four calls, so each was removed exactly once.
		EXPECT_EQ(_context->live.size(), 2uLL);
		EXPECT_TRUE(_context->live.contains(_root));
		EXPECT_TRUE(_context->live.contains(sibling));
		EXPECT_EQ(_context->removes, 4uLL);
	}

	TEST_F(DestroyComponent, DestroysTheWholeSubtree) {
		auto* const former = addChild(_root);
		auto* const top = addChild(_root);
		auto* const sibling = addChild(_root);
		auto* const nephew = addChild(sibling);
		for (auto i = 0uLL; i < 2uLL; ++i) {
			auto* const branch = addChild(top);
			for (auto j = 0uLL; j < 2uLL; ++j) {
				::hg::discard = addChild(addChild(branch));
			}
		}
		// Its place in the set goes to the last component, so the set is no longer in the order of adding.
		_actor->destroyComponent(*former);
		ASSERT_EQ(_context->live.size(), 14uLL);

		_actor->destroyComponent(*top);

		EXPECT_EQ(_actor->getComponents().size(), 3uLL);
		EXPECT_EQ(_context->live.size(), 3uLL);
		EXPECT_TRUE(_context->live.contains(_root));
		EXPECT_TRUE(_context->live.contains(sibling));
		EXPECT_TRUE(_context->live.contains(nephew));
		EXPECT_EQ(_context->removes, 12uLL);
	}

	TEST_F(DestroyComponent, DestroyedRootMakesRoomForANewOne) {
		::hg::discard = addChild(addChild(_root));
		::hg::discard = addChild(_root);

		_actor->destroyComponent(*_root);

		EXPECT_EQ(_actor->getComponents().size(), 0uLL);
		EXPECT_TRUE(_context->live.empty());
		EXPECT_EQ(_context->removes, 4uLL);
		ASSERT_FALSE(_actor->getRootComponent().has_value());

		auto* const next = &_actor->addComponent<HierarchyComponent>().value();

		EXPECT_EQ(_actor->getRootComponent().address(), next);
		EXPECT_EQ(next->getParentComponent(), nullptr);
		EXPECT_EQ(_actor->getComponents().size(), 1uLL);
		EXPECT_EQ(_context->live.size(), 1uLL);
		EXPECT_TRUE(_context->live.contains(next));
	}

	TEST_F(DestroyComponent, CallbackMayDestroyInTheSameBranch) {
		auto* const mid = addChild(_root);
		auto* const first = addChild(mid);
		auto* const second = addChild(mid);
		_context->onRemove = [this, mid, first, second](const ptr<HierarchyComponent> removed_) {
			for (auto* const other : { mid, first, second }) {
				if (other != removed_ && _context->removes <= 3uLL) {
					_actor->destroyComponent(*other);
				}
			}
		};

		_actor->destroyComponent(*mid);
		_context->onRemove = nullptr;

		EXPECT_EQ(_context->removes, 3uLL);
		EXPECT_EQ(_actor->getComponents().size(), 1uLL);
		EXPECT_TRUE(_context->live.contains(_root));
	}

	TEST_F(DestroyComponent, KeepsAChildOfAnotherActor) {
		auto other = CreateActor();
		auto& otherRoot = other->addComponent<HierarchyComponent>().value();
		// Each is the second component of its actor.
		auto& parent = other->addComponent<HierarchyComponent>({ .parent = Some(otherRoot) }).value();
		auto* const mid = addChild(_root);
		::hg::discard = addChild(mid);
		auto* const child = addChild(_root);
		// `addComponent` takes no parent of another actor.
		child->relocate(
			engine::acs::RelocationTable {
				1u,
				{ { reinterpret_cast<ptr<std::byte>>(_root), reinterpret_cast<ptr<std::byte>>(&parent) } }
			}
		);
		ASSERT_EQ(child->getParentComponent(), &parent);

		_actor->destroyComponent(*mid);

		EXPECT_EQ(_actor->getComponents().size(), 2uLL);
		EXPECT_TRUE(_context->live.contains(child));

		_actor->destroyComponent(*child);
	}

}
