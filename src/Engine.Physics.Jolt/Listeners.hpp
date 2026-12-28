#pragma once

/* Jolt stays textual and has to precede every import in a TU (`import std;` forbids std headers after it). */
#include <Jolt/Jolt.h>

#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/PhysicsSystem.h>

/**/

#include "ContactBuffers.hpp"
#include "SleepMark.hpp"

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
#endif

namespace hg::engine::physics {
	/**
	 * Records `OnContactAdded` / `OnContactRemoved` of opted-in bodies into per-worker buffers.
	 * Called from Jolt jobs: no suspend, no fiber-aware primitive, no log, no ACS. Points stay origin-relative until drain.
	 * The opt-in decision reads one flag per body index (`optIn_`, written by the world outside `Update`) and never a `Body`,
	 * because Jolt forbids touching bodies in `OnContactRemoved`.
	 */
	class ContactListenerImpl final :
		public JPH::ContactListener {
	public:
		ContactListenerImpl(ref<const Vector<u8>> optIn_, ref<ContactBuffers<ContactRecord>> buffers_) noexcept;

	private:
		ref<const Vector<u8>> _optIn;
		ref<ContactBuffers<ContactRecord>> _buffers;

	public:
		void OnContactAdded(
			ref<const JPH::Body> body1_,
			ref<const JPH::Body> body2_,
			ref<const JPH::ContactManifold> manifold_,
			ref<JPH::ContactSettings> settings_
		) override;

		void OnContactRemoved(ref<const JPH::SubShapeIDPair> pair_) override;

	private:
		[[nodiscard]] bool optedIn(const JPH::BodyID first_, const JPH::BodyID second_) const noexcept;
	};

	/**
	 * Lists the index of every body that fell asleep, once per drain, so any number of changes fits between two drains.
	 * Jolt holds the body locked during a callback, so a mark has one writer at a time and needs no lock.
	 */
	class ActivationListenerImpl final :
		public JPH::BodyActivationListener {
	public:
		ActivationListenerImpl(ref<Vector<SleepMark>> sleepMarks_, ref<ContactBuffers<u32>> sleepers_) noexcept;

	private:
		ref<Vector<SleepMark>> _sleepMarks;
		ref<ContactBuffers<u32>> _sleepers;

	public:
		void OnBodyActivated(ref<const JPH::BodyID> body_, const JPH::uint64 userData_) override;

		void OnBodyDeactivated(ref<const JPH::BodyID> body_, const JPH::uint64 userData_) override;
	};
}
