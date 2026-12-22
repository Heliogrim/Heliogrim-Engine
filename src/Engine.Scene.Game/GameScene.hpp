#pragma once

#include "SceneComponentQueue.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Physics.Scene;
import Engine.Render.Scene;
import Engine.Scene;
#endif

namespace hg::engine::scene {
	class GameScene final :
		public Scene<physics::PhysicsSceneSystem, render::RenderSceneSystem>,
		public SceneComponentQueue<GameScene> {
	public:
		using this_type = GameScene;

	public:
		~GameScene() noexcept override = default;

	public:
		void add(const __restricted_ptr<const MetaClass> metaClass_, std::span<const ptr<SceneComponent>> components_) {
			forEachSystem(
				[metaClass_, components_](const ptr<SceneSystemBase> sys_) {
					sys_->add(metaClass_, components_);
				}
			);
		}

		void remove(const __restricted_ptr<const MetaClass> metaClass_, std::span<const ptr<const SceneComponent>> components_) {
			forEachSystem(
				[metaClass_, components_](const ptr<SceneSystemBase> sys_) {
					sys_->remove(metaClass_, components_);
				}
			);
		}

	public:
		void broadcast(SceneBroadcastFlags flags_) override;

	public:
		[[nodiscard]] nmpt<IComponentRegisterContext> registerContext() noexcept override;
	};
}
