#pragma once

#include <Jolt/Jolt.h>

#include <Jolt/Core/JobSystem.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyID.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::test {
	inline constexpr auto pileStaticLayer = JPH::ObjectLayer { 0 };
	inline constexpr auto pileMovingLayer = JPH::ObjectLayer { 1 };

	inline constexpr auto pileStaticBroadPhase = JPH::BroadPhaseLayer { 0 };
	inline constexpr auto pileMovingBroadPhase = JPH::BroadPhaseLayer { 1 };

	/**
	 * Two layers (static, moving): static collides with moving only.
	 */
	class PileLayers final :
		public JPH::BroadPhaseLayerInterface,
		public JPH::ObjectVsBroadPhaseLayerFilter,
		public JPH::ObjectLayerPairFilter {
	public:
		[[nodiscard]] JPH::uint GetNumBroadPhaseLayers() const override {
			return 2u;
		}

		[[nodiscard]] JPH::BroadPhaseLayer GetBroadPhaseLayer(const JPH::ObjectLayer layer_) const override {
			return layer_ == pileStaticLayer ? pileStaticBroadPhase : pileMovingBroadPhase;
		}

		#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
		[[nodiscard]] const char* GetBroadPhaseLayerName(const JPH::BroadPhaseLayer layer_) const override {
			return layer_ == pileStaticBroadPhase ? "Static" : "Moving";
		}
		#endif

		[[nodiscard]] bool ShouldCollide(const JPH::ObjectLayer object_, const JPH::BroadPhaseLayer broadPhase_) const override {
			return object_ == pileMovingLayer || broadPhase_ == pileMovingBroadPhase;
		}

		[[nodiscard]] bool ShouldCollide(const JPH::ObjectLayer lhs_, const JPH::ObjectLayer rhs_) const override {
			return lhs_ == pileMovingLayer || rhs_ == pileMovingLayer;
		}
	};

	/**
	 * Owns a Jolt system with its layers, a temp allocator sized from the body capacity and a job system.
	 */
	class PileWorld {
	public:
		/**
		 * @param maxBodies_ Body capacity of the system; also scales the temp allocator.
		 * @param threads_ Worker thread count of the job system; zero runs single threaded.
		 */
		explicit PileWorld(u32 maxBodies_, u32 threads_);

		~PileWorld() {
			delete jobs;
		}

	public:
		JPH::EPhysicsUpdateError step() {
			return system.Update(1.F / 60.F, 1, &temp, jobs);
		}

	public:
		PileLayers layers;
		JPH::PhysicsSystem system;
		JPH::TempAllocatorImpl temp;
		ptr<JPH::JobSystem> jobs;
	};

	/**
	 * A static floor and four walls (a pit) plus N dynamic boxes and spheres on a grid, falling into the pit.
	 */
	struct PileScene {
		static PileScene build(ref<JPH::PhysicsSystem> system_, u32 dynamicBodies_, bool switchable_);

	public:
		Vector<JPH::BodyID> bodies;
		JPH::BodyID floor;
	};

	/**
	 * Fnv-1a over position and rotation, in the given BodyID order.
	 */
	[[nodiscard]] u64 hashBodies(ref<const JPH::PhysicsSystem> system_, std::span<const JPH::BodyID> bodies_);
}
