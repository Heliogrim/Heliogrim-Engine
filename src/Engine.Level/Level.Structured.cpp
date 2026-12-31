module Engine.Level;

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Serialization;
import Engine.Serialization.Structures;

using namespace ::hg::engine::serialization;
using namespace ::hg::engine::core;
using namespace ::hg;

// Members of declarations that stay attached to the global module.
extern "C++" {
	template <>
	void access::Structure<engine::core::Level>::serialize(const engine::core::Level& self_, mref<StructScopedSlot> record_) {
		Structure<math::Bounding>::serialize(self_._bounding, record_.insertStructSlot("bounding"));

		/**/

		const auto serial = engine::SerializationModule::get();
		auto sequence = record_.insertRecordSlot(Symbols::Components).intoSeq();

		for (const auto actor : self_.getActors()) {

			const auto actorTypeId = actor->getMetaClass()->typeId();
			auto fnSet = serial->getActorScheme(actorTypeId);
			::hg::assertrt(fnSet.has_value());

			fnSet->serialize(*actor, sequence.addRecordSlot().intoStruct());
		}
	}

	template <>
	void access::Structure<engine::core::Level>::hydrate(cref<StructScopedSlot> record_, engine::core::Level& target_) {
		auto load = LevelLoad {};
		if (load.stage(record_, target_)) {
			load.commit();
		}
	}
}
