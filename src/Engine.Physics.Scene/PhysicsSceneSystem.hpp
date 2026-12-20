#pragma once

#include "PhysicsSceneRegistry.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
import Engine.Physics.Jolt;
import Engine.Scene;
#endif

namespace hg::engine::physics {
	class PhysicsSceneSystem :
		public scene::SceneSystem<PhysicsSceneSystem> {
	public:
		using this_type = PhysicsSceneSystem;

	public:
		PhysicsSceneSystem();

		~PhysicsSceneSystem() override;

	private:
		PhysicsSceneRegistry _registry;
		UniquePtr<PhysicsWorld> _world;
		PhysicsEvents _events;

	public:
		[[nodiscard]] ref<PhysicsSceneRegistry> getRegistry() noexcept;

		[[nodiscard]] Opt<ref<PhysicsWorld>> world() noexcept;

		/**
		 * The batch sealed by the last `readback`; empty with `epoch == 0` while there is no world or no readback yet.
		 */
		[[nodiscard]] ref<const PhysicsEvents> events() const noexcept;

	public:
		void prepare() override;

		void cleanup() override;

	public:
		void broadcast(scene::SceneBroadcastFlags) override;

		void update(scene::SceneUpdateFlags) override;

		void readback();

		void postprocess(scene::ScenePostProcessFlags) override;

	public:
		void add(const ptr<const MetaClass> meta_, std::span<const ptr<SceneComponent>> batch_) override;

		void remove(const ptr<const MetaClass> meta_, std::span<const ptr<const SceneComponent>> batch_) override;

		void clear() override;

		void relocate(ref<const acs::RelocationTable> table_) override;
	};
}
