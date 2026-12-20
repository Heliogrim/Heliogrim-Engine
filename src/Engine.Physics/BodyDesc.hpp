#pragma once

#include "PhysicsLayer.hpp"
#include "ShapeHandle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::physics {
	enum class MotionType : u8 {
		eStatic,
		eKinematic,
		eDynamic
	};

	enum class BodyTier : u8 {
		eFull,
		eProxy,
		eFrozen
	};

	/**
	 * Creation parameters of one body; a mass of zero is computed from the shape.
	 */
	struct BodyDesc {
		ShapeHandle shape = ShapeHandle {};
		MotionType motion = MotionType::eDynamic;
		ObjectLayer layer = ObjectLayer::eMoving;
		BodyTier tier = BodyTier::eProxy;
		math::WorldPosition position = math::WorldPosition {};
		math::fquaternion rotation = math::fquaternion::make_identity();
		float mass = 0.F;
		bool contactEvents = false;
		bool allowTierSwitch = false;
	};
}
