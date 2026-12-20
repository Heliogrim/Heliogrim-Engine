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
		[[nodiscard]] ptr<const char> GetBroadPhaseLayerName(const JPH::BroadPhaseLayer layer_) const override {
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
		 * @param maxBodyPairs_ Body pair capacity of the system.
		 * @param maxContactConstraints_ Contact constraint capacity of the system.
		 */
		explicit PileWorld(
			const u32 maxBodies_,
			const u32 threads_,
			const u32 maxBodyPairs_ = 1u << 18u,
			const u32 maxContactConstraints_ = 1u << 17u
		);

		~PileWorld() {
			delete jobs;
		}

	public:
		PileLayers layers;
		JPH::PhysicsSystem system;
		JPH::TempAllocatorImpl temp;
		ptr<JPH::JobSystem> jobs;

	public:
		JPH::EPhysicsUpdateError step() {
			return system.Update(1.F / 60.F, 1, &temp, jobs);
		}
	};

	/**
	 * A static floor and four walls (a pit) plus N dynamic boxes and spheres on a grid, falling into the pit.
	 */
	struct PileScene {
	public:
		Vector<JPH::BodyID> bodies;
		JPH::BodyID floor;

		static PileScene build(ref<JPH::PhysicsSystem> system_, const u32 dynamicBodies_, const bool switchable_);
	};

	/**
	 * Fnv-1a over position and rotation, in the given BodyID order.
	 */
	[[nodiscard]] u64 hashBodies(ref<const JPH::PhysicsSystem> system_, const std::span<const JPH::BodyID> bodies_);
}
