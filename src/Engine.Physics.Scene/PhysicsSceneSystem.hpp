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

		struct ReadbackStats {
			u32 visited = 0u;
		};

	private:
		struct TrackedBody {
			ptr<SceneComponent> component;
			MotionType motion;
			bool nested;
		};

		struct NestedBody {
			BodyHandle body;
			Vector<BodyHandle> ancestors;
		};

	public:
		PhysicsSceneSystem();

		~PhysicsSceneSystem() override;

	private:
		PhysicsSceneRegistry _registry;
		UniquePtr<PhysicsWorld> _world;
		PhysicsEvents _events;

		DenseMap<BodyHandle, TrackedBody> _bodies;

		// ancestors first
		Vector<NestedBody> _nested;
		bool _nestedStale = false;

		ReadbackStats _readbackStats;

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

	private:
		void rebuildNested();

		void writePose(const BodyHandle body_, ref<SceneComponent> component_);

	public:
		void add(const ptr<const MetaClass> meta_, std::span<const ptr<SceneComponent>> batch_) override;

		void remove(const ptr<const MetaClass> meta_, std::span<const ptr<const SceneComponent>> batch_) override;

		void clear() override;

		void relocate(ref<const acs::RelocationTable> table_) override;

	public:
		void trackBody(const BodyHandle body_, ref<SceneComponent> component_, const MotionType motion_);

		void untrackBody(const BodyHandle body_);

	public:
		[[nodiscard]] ReadbackStats readbackStats() const noexcept;
	};
}
