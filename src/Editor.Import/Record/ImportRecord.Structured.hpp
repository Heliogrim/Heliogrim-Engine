#pragma once

// Not part of the module interface: included by the structure definition and by tests that craft archives.
#if not defined(HG_MODULE_INTERFACE_UNIT)
#include "ImportRecord.hpp"

import Engine.Common;
import Engine.Serialization;

namespace hg::editor::import {
	/** Hydrates all known keys; returns false on data that must fail the load (e.g. a bad digest). */
	bool hydrateRecord(ref<const engine::serialization::StructScopedSlot> root_, ref<ImportRecord> target_);
}

namespace hg::engine::serialization {
	template <>
	void access::Structure<editor::import::ImportRecord>::serialize(
		const editor::import::ImportRecord& self_,
		mref<StructScopedSlot> record_
	);

	template <>
	void access::Structure<editor::import::ImportRecord>::hydrate(
		ref<const StructScopedSlot> record_,
		ref<editor::import::ImportRecord> target_
	);
}
#endif
