#pragma once

/* Jolt stays textual and has to precede every import in a TU (`import std;` forbids std headers after it). */
#include <Jolt/Jolt.h>

#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/PhysicsSystem.h>

/**/

import Engine.Asserts;
import Engine.Common;
import Engine.Physics;

namespace hg::engine::physics {
	namespace PhysicsLayer {
		inline constexpr auto eStatic = static_cast<JPH::ObjectLayer>(ObjectLayer::eStatic);
		inline constexpr auto eMoving = static_cast<JPH::ObjectLayer>(ObjectLayer::eMoving);
	}

	struct ObjectLayerPairFilterImpl : JPH::ObjectLayerPairFilter {
		[[nodiscard]] bool ShouldCollide(const JPH::ObjectLayer lhs_, const JPH::ObjectLayer rhs_) const noexcept override {
			switch (lhs_) {
				case PhysicsLayer::eStatic: { return rhs_ == PhysicsLayer::eMoving; }
				case PhysicsLayer::eMoving: return true;
				default: return false;
			}
		}
	};

	namespace BroadPhaseLayer {
		inline constexpr auto eStatic = JPH::BroadPhaseLayer { 0 };
		inline constexpr auto eMoving = JPH::BroadPhaseLayer { 1 };
	}

	struct BroadPhaseLayerImpl : JPH::BroadPhaseLayerInterface {
		BroadPhaseLayerImpl() :
			objectToBroadPhaseMapping {} {
			objectToBroadPhaseMapping[PhysicsLayer::eStatic] = BroadPhaseLayer::eStatic;
			objectToBroadPhaseMapping[PhysicsLayer::eMoving] = BroadPhaseLayer::eMoving;
		};

	private:
		Array<JPH::BroadPhaseLayer, 2> objectToBroadPhaseMapping;

	public:
		[[nodiscard]] JPH::uint GetNumBroadPhaseLayers() const noexcept override {
			return objectToBroadPhaseMapping.size();
		}

		[[nodiscard]] JPH::BroadPhaseLayer GetBroadPhaseLayer(const JPH::ObjectLayer layer_) const override {
			::hg::assertd(layer_ < 2u);
			return objectToBroadPhaseMapping[layer_];
		}

		#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
		[[nodiscard]] ptr<const char> GetBroadPhaseLayerName(const JPH::BroadPhaseLayer layer_) const override {
			switch (static_cast<JPH::BroadPhaseLayer::Type>(layer_)) {
				case static_cast<JPH::BroadPhaseLayer::Type>(BroadPhaseLayer::eStatic): return "Static";
				case static_cast<JPH::BroadPhaseLayer::Type>(BroadPhaseLayer::eMoving): return "Moving";
				default: {
					::hg::assertd(false);
					return "Unknown";
				}
			}
		}
		#endif
	};

	struct ObjectVsBroadPhaseLayerFilterImpl : JPH::ObjectVsBroadPhaseLayerFilter {
		[[nodiscard]] bool ShouldCollide(const JPH::ObjectLayer objectLayer_, const JPH::BroadPhaseLayer broadPhaseLayer_) const override {
			switch (objectLayer_) {
				case PhysicsLayer::eStatic: return broadPhaseLayer_ == BroadPhaseLayer::eMoving;
				case PhysicsLayer::eMoving: return true;
				default: {
					::hg::assertd(false);
					return false;
				}
			}
		}
	};

	template <typename... Interfaces_>
	struct PhysicsSystemHooks :
		public Interfaces_... {
		template <IsAnyOf<Interfaces_...> Interface_>
		[[nodiscard]] ref<Interface_> getInterface() noexcept {
			return static_cast<ref<Interface_>>(*this);
		}
	};

	class JphPhysicsSystemHooks :
		public PhysicsSystemHooks<ObjectLayerPairFilterImpl, BroadPhaseLayerImpl, ObjectVsBroadPhaseLayerFilterImpl> {
	public:
		using PhysicsSystemHooks::PhysicsSystemHooks;
	};
}
