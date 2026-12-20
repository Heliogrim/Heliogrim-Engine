#include "Listeners.hpp"

/**/

import Engine.Common;
import Engine.Physics;
import std;

using namespace hg::engine::physics;
using namespace hg;

ContactListenerImpl::ContactListenerImpl(ref<const Vector<u8>> optIn_, ref<ContactBuffers<ContactRecord>> buffers_) noexcept :
	_optIn(optIn_),
	_buffers(buffers_) {}

void ContactListenerImpl::OnContactAdded(
	ref<const JPH::Body> body1_,
	ref<const JPH::Body> body2_,
	ref<const JPH::ContactManifold> manifold_,
	ref<JPH::ContactSettings>
) {

	if (not optedIn(body1_.GetID(), body2_.GetID()) || manifold_.mRelativeContactPointsOn1.empty()) {
		return;
	}

	const auto point = manifold_.GetWorldSpaceContactPointOn1(0u);
	const auto normal = manifold_.mWorldSpaceNormal;

	auto record = ContactRecord {
		.a = BodyHandle { body1_.GetID().GetIndexAndSequenceNumber() },
		.b = BodyHandle { body2_.GetID().GetIndexAndSequenceNumber() },
		.kind = ContactKind::eAdded,
		.point = math::WorldPosition {
			math::dvec3 { static_cast<double>(point.GetX()), static_cast<double>(point.GetY()), static_cast<double>(point.GetZ()) }
		},
		.normal = math::fvec3 { normal.GetX(), normal.GetY(), normal.GetZ() }
	};

	// The normal points from body 1 to body 2; the record is ordered by handle, so the normal follows.
	if (record.b < record.a) {
		std::swap(record.a, record.b);
		record.normal = math::fvec3 { -record.normal.x, -record.normal.y, -record.normal.z };
	}

	_buffers.push(record);
}

void ContactListenerImpl::OnContactRemoved(ref<const JPH::SubShapeIDPair> pair_) {

	// The flags outlive `destroyBody`, so a removal that arrives after a destroy is still decided by the opt-in and tombstoned at drain.
	if (not optedIn(pair_.GetBody1ID(), pair_.GetBody2ID())) {
		return;
	}

	auto record = ContactRecord {
		.a = BodyHandle { pair_.GetBody1ID().GetIndexAndSequenceNumber() },
		.b = BodyHandle { pair_.GetBody2ID().GetIndexAndSequenceNumber() },
		.kind = ContactKind::eRemoved,
		.point = math::WorldPosition {},
		.normal = math::fvec3 { 0.F, 0.F, 0.F }
	};
	if (record.b < record.a) {
		std::swap(record.a, record.b);
	}

	_buffers.push(record);
}

bool ContactListenerImpl::optedIn(const JPH::BodyID first_, const JPH::BodyID second_) const noexcept {
	return (_optIn[first_.GetIndex()] | _optIn[second_.GetIndex()]) != 0u;
}

ActivationListenerImpl::ActivationListenerImpl(ref<ContactBuffers<ActivationRecord>> buffers_) noexcept :
	_buffers(buffers_) {}

void ActivationListenerImpl::OnBodyActivated(ref<const JPH::BodyID> body_, JPH::uint64) {
	_buffers.push(ActivationRecord { .body = BodyHandle { body_.GetIndexAndSequenceNumber() }, .active = true });
}

void ActivationListenerImpl::OnBodyDeactivated(ref<const JPH::BodyID> body_, JPH::uint64) {
	_buffers.push(ActivationRecord { .body = BodyHandle { body_.GetIndexAndSequenceNumber() }, .active = false });
}
