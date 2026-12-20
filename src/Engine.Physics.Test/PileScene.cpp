#include "pch.h"

/**/

#include "PileScene.hpp"

/**/

import Engine.Common;

using namespace hg;

namespace hg::test {
	PileWorld::PileWorld(const u32 maxBodies_, const u32 threads_, const u32 maxBodyPairs_, const u32 maxContactConstraints_) :
		// shortcut: 15 KiB per body slot (about 300 MiB at 20k), measured against a 10k body pile only;
		// the floor covers the fixed pair and constraint caps.
		temp(std::max(128u * 1024u * 1024u, maxBodies_ * 15u * 1024u)),
		jobs(
			threads_ == 0u ?
				static_cast<ptr<JPH::JobSystem>>(new JPH::JobSystemSingleThreaded(JPH::cMaxPhysicsJobs)) :
				static_cast<ptr<JPH::JobSystem>>(
					new JPH::JobSystemThreadPool(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, static_cast<int>(threads_))
				)
		) {
		system.Init(maxBodies_, 0u, maxBodyPairs_, maxContactConstraints_, layers, layers, layers);
	}

	/**/

	PileScene PileScene::build(ref<JPH::PhysicsSystem> system_, const u32 dynamicBodies_, const bool switchable_) {

		auto& bodyInterface = system_.GetBodyInterface();
		auto scene = PileScene {};

		/**/

		constexpr auto spacing = 1.2F;
		constexpr auto half = 0.4F;

		const auto side = static_cast<u32>(std::ceil(std::cbrt(static_cast<float>(dynamicBodies_))));
		const auto extent = 0.5F * static_cast<float>(side) * spacing + 1.F;
		constexpr auto wallHalfHeight = 20.F;

		const auto staticBox = [&](const JPH::Vec3 halfExtent_, const JPH::Vec3 position_) {
			auto settings = JPH::BodyCreationSettings {
				new JPH::BoxShape(halfExtent_), JPH::RVec3 { position_ }, JPH::Quat::sIdentity(), JPH::EMotionType::Static, pileStaticLayer
			};
			return bodyInterface.CreateAndAddBody(settings, JPH::EActivation::DontActivate);
		};

		scene.floor = staticBox(JPH::Vec3 { extent, 1.F, extent }, JPH::Vec3 { 0.F, -1.F, 0.F });
		staticBox(JPH::Vec3 { 1.F, wallHalfHeight, extent }, JPH::Vec3 { extent + 1.F, wallHalfHeight, 0.F });
		staticBox(JPH::Vec3 { 1.F, wallHalfHeight, extent }, JPH::Vec3 { -extent - 1.F, wallHalfHeight, 0.F });
		staticBox(JPH::Vec3 { extent, wallHalfHeight, 1.F }, JPH::Vec3 { 0.F, wallHalfHeight, extent + 1.F });
		staticBox(JPH::Vec3 { extent, wallHalfHeight, 1.F }, JPH::Vec3 { 0.F, wallHalfHeight, -extent - 1.F });

		/**/

		const auto boxShape = JPH::Ref<JPH::Shape> { new JPH::BoxShape(JPH::Vec3 { half, half, half }) };
		const auto sphereShape = JPH::Ref<JPH::Shape> { new JPH::SphereShape(half) };

		scene.bodies.reserve(dynamicBodies_);
		for (auto idx = 0u; idx < dynamicBodies_; ++idx) {

			const auto x = (static_cast<float>(idx % side) - 0.5F * static_cast<float>(side)) * spacing;
			const auto z = (static_cast<float>((idx / side) % side) - 0.5F * static_cast<float>(side)) * spacing;
			const auto y = 1.F + static_cast<float>(idx / (side * side)) * spacing;

			auto settings = JPH::BodyCreationSettings {
				(idx % 2u == 0u) ? boxShape.GetPtr() : sphereShape.GetPtr(),
				JPH::RVec3 { JPH::Vec3 { x, y, z } },
				JPH::Quat::sIdentity(),
				JPH::EMotionType::Dynamic,
				pileMovingLayer
			};
			settings.mAllowDynamicOrKinematic = switchable_;
			// Keeps every step at full cost, so the step time of a settled pile is not flattered by sleeping islands.
			settings.mAllowSleeping = false;

			scene.bodies.push_back(bodyInterface.CreateAndAddBody(settings, JPH::EActivation::Activate));
		}

		system_.OptimizeBroadPhase();
		return scene;
	}

	/**/

	u64 hashBodies(ref<const JPH::PhysicsSystem> system_, const std::span<const JPH::BodyID> bodies_) {

		const auto& bodyInterface = system_.GetBodyInterface();

		auto values = Vector<double> {};
		values.reserve(bodies_.size() * 7uz);

		for (const auto& id : bodies_) {
			auto position = JPH::RVec3 {};
			auto rotation = JPH::Quat {};
			bodyInterface.GetPositionAndRotation(id, position, rotation);

			values.push_back(static_cast<double>(position.GetX()));
			values.push_back(static_cast<double>(position.GetY()));
			values.push_back(static_cast<double>(position.GetZ()));
			values.push_back(static_cast<double>(rotation.GetX()));
			values.push_back(static_cast<double>(rotation.GetY()));
			values.push_back(static_cast<double>(rotation.GetZ()));
			values.push_back(static_cast<double>(rotation.GetW()));
		}

		return hash::fnv1a(string_view { reinterpret_cast<ptr<const char>>(values.data()), values.size() * sizeof(double) });
	}
}
