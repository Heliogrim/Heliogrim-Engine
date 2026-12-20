#pragma once

#include "BodyHandle.hpp"

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::physics {
	enum class ContactKind : u8 {
		eAdded,
		eRemoved
	};

	/**
	 * One contact begin or end between two bodies, with `a < b`.
	 * `normal` points from `a` toward `b`. An `eRemoved` record carries no contact point: `point` is `WorldPosition {}`
	 * (not the world origin) and `normal` is zero.
	 * `aDestroyed` / `bDestroyed` mark a body that was destroyed before the batch was sealed.
	 *
	 * Jolt reports contacts per sub-shape pair, so one body pair can produce several records in one batch.
	 *
	 * A pair that falls asleep keeps its contact: no `eRemoved` is reported for it. Waking such a pair reports `eAdded`
	 * again (measured: once, on the first step after the wake), so consumers must treat `eAdded` as idempotent per pair.
	 * After a pair fell asleep, destroying a body or moving it without activation may produce no `eRemoved`. Only a
	 * destruction in the step directly after the pair fell asleep was seen to report one, so consumers must treat the
	 * destruction of a body as the end of all its contacts.
	 */
	struct ContactRecord {
		BodyHandle a;
		BodyHandle b;
		ContactKind kind;
		math::WorldPosition point;
		math::fvec3 normal;
		bool aDestroyed = false;
		bool bDestroyed = false;
	};

	/**
	 * One sealed batch per step, sorted by `(kind, a, b, point, normal)`.
	 */
	struct PhysicsEvents {
	public:
		u64 epoch = 0;
		/** Records dropped from this batch: past `PhysicsWorldLimits::maxContactEventsPerStep` or a writer slot's cap. */
		u64 overflowCount = 0;
		Vector<ContactRecord> records;
	};
}
