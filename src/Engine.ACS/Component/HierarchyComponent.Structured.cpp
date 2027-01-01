module;

module Engine.ACS;

import Engine.Serialization;
import Engine.Serialization.Structures;

// Specializations of a global-module template.
extern "C++" namespace hg::engine::serialization {
	template <>
	void access::Structure<HierarchyComponent>::serialize(
		const HierarchyComponent& self_,
		mref<StructScopedSlot> record_
	) {
		Structure<math::Bounding>::serialize(self_._boundaries, record_.insertStructSlot("boundaries"));
		Structure<math::Transform>::serialize(self_._localTransform, record_.insertStructSlot("localTransform"));

		/**/

		return Structure<LogicComponent>::serialize(self_, ::hg::move(record_));
	}

	template <>
	void access::Structure<HierarchyComponent>::hydrate(
		cref<StructScopedSlot> record_,
		ref<HierarchyComponent> target_
	) {
		Structure<LogicComponent>::hydrate(record_, target_);

		/**/

		Structure<math::Bounding>::hydrate(record_.getStructSlot("boundaries"), target_._boundaries);

		auto localTransform = math::Transform { target_._localTransform };
		Structure<math::Transform>::hydrate(record_.getStructSlot("localTransform"), localTransform);
		target_.setLocalTransform(localTransform);

		// A load writes values past the setters.
		target_.mark<engine::acs::ChangeKind::eValue>();
	}
}
