#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::physics {
	/** Size of the Jolt contact constraint as of Jolt 5.5.0; PhysicsTempAllocator.cpp static_asserts it against Jolt. */
	inline constexpr u64 contactConstraintBytes = 864uLL;

	/**
	 * Capacity of one physics world; the defaults are the values the scene system used before limits were explicit.
	 */
	struct PhysicsWorldLimits {
		u32 maxBodies = 1024u;
		u32 maxBodyMutexes = 0u;
		u32 maxBodyPairs = 65536u;
		u32 maxContactConstraints = 10240u;
		/** Contact records per sealed `PhysicsEvents` batch; the excess is counted in `overflowCount` and dropped. */
		u32 maxContactEventsPerStep = 65'536u;

	public:
		/**
		 * Temp block of one world: 880 B per contact constraint + 64 B per body + 1 MiB, at least 10 MiB, in whole MiB.
		 * The contact buffer dominates and is constant per Update; the pair limit is not part of the term.
		 */
		[[nodiscard]] u64 tempBlockBytes() const noexcept;
	};

	enum class OriginPolicy : u8 {
		/** One origin per world, fixed at creation. */
		eFixed,
		/** Reserved: one origin per region, not implemented yet. */
		ePerRegion
	};

	struct PhysicsWorldDesc {
		math::WorldPosition origin = math::WorldPosition {};
		PhysicsWorldLimits limits = PhysicsWorldLimits {};
		OriginPolicy policy = OriginPolicy::eFixed;
	};
}
