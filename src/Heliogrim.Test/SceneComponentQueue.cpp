#include "pch.h"

/**/

import Engine.ACS;
import Engine.Common;
import Engine.Physics.Components;
import Engine.Scene;
import Engine.Scene.Game;

using namespace hg::engine::scene;
using namespace hg;

namespace HeliogrimApi::scene_queue {
	class CountingScene final :
		public SceneBase,
		public SceneComponentQueue<CountingScene> {
	public:
		size_t added = 0uLL;
		size_t removed = 0uLL;
		DenseSet<ptr<const SceneComponent>> live {};

		void commit() {
			commitChanges<>();
		}

		void add(const ptr<const MetaClass>, std::span<const ptr<SceneComponent>> components_) {
			added += components_.size();
			for (const auto* const component : components_) {
				live.insert(component);
			}
		}

		void remove(const ptr<const MetaClass>, std::span<const ptr<const SceneComponent>> components_) {
			removed += components_.size();
			for (const auto* const component : components_) {
				live.erase(component);
			}
		}

		void prepare() override {}

		void cleanup() override {}

		void broadcast(SceneBroadcastFlags) override {}

		void update(SceneUpdateFlags) override {}

		void postprocess(ScenePostProcessFlags) override {}

		bool add(const ptr<SceneComponent>) override {
			return false;
		}

		bool remove(const ptr<const SceneComponent>) override {
			return false;
		}

		[[nodiscard]] nmpt<IComponentRegisterContext> registerContext() noexcept override {
			return this;
		}

		[[nodiscard]] bool hasSceneSystem(const ptr<const MetaClass>) const noexcept override {
			return false;
		}

		[[nodiscard]] nmpt<SceneSystemBase> getSceneSystem(size_t) const noexcept override {
			return nullptr;
		}

		[[nodiscard]] nmpt<SceneSystemBase> getSceneSystem(const ptr<const MetaClass>) const noexcept override {
			return nullptr;
		}
	};

	TEST(SceneComponentQueue, ConcurrentQueueingWhileCommittingLosesNothing) {
		constexpr size_t producers = 4uLL;
		constexpr size_t perProducer = 2000uLL;

		Vector<uptr<BoxShapeCollisionComponent>> components {};
		for (size_t idx = 0; idx < producers * perProducer; ++idx) {
			components.emplace_back(make_uptr<BoxShapeCollisionComponent>(ComponentGuid {}, CachedActorPointer {}, nullptr));
		}

		CountingScene scene {};
		std::atomic_bool done { false };

		std::thread committer {
			[&scene, &done]() {
				while (not done.load(std::memory_order_acquire)) {
					scene.commit();
				}
			}
		};

		std::vector<std::thread> threads {};
		for (size_t producer = 0; producer < producers; ++producer) {
			threads.emplace_back(
				[&scene, &components, producer]() {
					const auto context = scene.registerContext();
					for (size_t idx = 0; idx < perProducer; ++idx) {
						auto* const component = components[producer * perProducer + idx].get();
						context->add(component);
						if (idx + 1uLL != perProducer) {
							context->remove(component);
						}
					}
				}
			);
		}

		for (auto& thread : threads) {
			thread.join();
		}
		done.store(true, std::memory_order_release);
		committer.join();
		scene.commit();

		EXPECT_EQ(scene.live.size(), producers);
		for (size_t producer = 0; producer < producers; ++producer) {
			EXPECT_TRUE(scene.live.contains(components[producer * perProducer + perProducer - 1uLL].get()));
		}
		EXPECT_EQ(scene.removed, producers * (perProducer - 1uLL));
	}

	TEST(SceneComponentQueue, RemoveWithdrawsQueuedAdd) {
		const auto a = make_uptr<BoxShapeCollisionComponent>(ComponentGuid {}, CachedActorPointer {}, nullptr);
		const auto b = make_uptr<BoxShapeCollisionComponent>(ComponentGuid {}, CachedActorPointer {}, nullptr);

		CountingScene scene {};
		const auto context = scene.registerContext();
		context->add(a.get());
		context->add(b.get());
		context->remove(a.get());
		scene.commit();

		EXPECT_EQ(scene.added, 1uLL);
		EXPECT_EQ(scene.removed, 1uLL); // the remove is still queued: a may have an older model
		EXPECT_FALSE(scene.live.contains(a.get()));
		EXPECT_TRUE(scene.live.contains(b.get()));
	}

	TEST(SceneComponentQueue, RemoveThenAddOfOneAddressKeepsBoth) {
		const auto a = make_uptr<BoxShapeCollisionComponent>(ComponentGuid {}, CachedActorPointer {}, nullptr);

		CountingScene scene {};
		const auto context = scene.registerContext();
		context->add(a.get());
		scene.commit();
		context->remove(a.get());
		context->add(a.get());
		scene.commit();

		EXPECT_EQ(scene.added, 2uLL);
		EXPECT_EQ(scene.removed, 1uLL);
		EXPECT_TRUE(scene.live.contains(a.get()));
	}
}
