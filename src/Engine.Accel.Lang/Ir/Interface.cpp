#include "Interface.hpp"

#include "Typecheck.hpp"

import std;

using namespace hg::engine::accel::lang;
using namespace hg;

Vector<ir::InterfaceEntry> ir::computeInterface(ref<const Module> mod_) {
	Vector<InterfaceEntry> entries {};
	entries.reserve(mod_.bindings.size());
	for (const auto& binding : mod_.bindings) {
		if (binding.bindClass == BindClass::eWorkgroup) {
			continue;
		}
		// Merged or synthesized bindings may carry a source index spanIn would assert on.
		const bool located = not binding.implicit && binding.loc.source < std::max(mod_.sources.size(), 1uz);
		entries.emplace_back(
			InterfaceEntry {
				binding.id, binding.type, binding.mode, binding.bindClass, binding.implicit, binding.input, binding.arrayed,
				describeType(mod_.types, binding.type), binding.patch,
				located ? diag::Location { spanIn(mod_, binding.loc) } : diag::Location {}, storageAccessOf(binding)
			}
		);
	}

	std::ranges::sort(
		entries,
		[](ref<const InterfaceEntry> a_, ref<const InterfaceEntry> b_) {
			return std::forward_as_tuple(not a_.input, a_.id, a_.mode, a_.cls, a_.implicit, a_.type.index) <
				std::forward_as_tuple(not b_.input, b_.id, b_.mode, b_.cls, b_.implicit, b_.type.index);
		}
	);
	return entries;
}

ir::StorageAccess ir::storageAccessOf(ref<const BindingDecl> binding_) noexcept {
	const auto storageBuffer = binding_.bindClass == BindClass::eStorageBuffer;
	if (not storageBuffer && binding_.bindClass != BindClass::eStorageImage) {
		return StorageAccess::eNone;
	}

	switch (binding_.access) {
		// as GLSL: a `read` storage buffer is read-only only as an input, an output with default access stays writable
		case Access::eRead: return storageBuffer && not binding_.input ? StorageAccess::eReadWrite : StorageAccess::eReadOnly;
		case Access::eWrite: return StorageAccess::eWriteOnly;
		case Access::eReadWrite: return StorageAccess::eReadWrite;
	}

	return StorageAccess::eReadWrite;
}

ir::InterfaceDesc ir::describeInterface(ref<const Module> mod_) {
	InterfaceDesc desc { .stage = mod_.entry, .entries = computeInterface(mod_) };
	if (mod_.entry == EntryKind::eCompute) {
		desc.workgroupSize = mod_.attributes.localSize;
	}
	for (const auto& constant : mod_.constants) {
		if (constant.specId.has_value()) {
			desc.specConstantIds.emplace_back(*constant.specId);
		}
	}
	return desc;
}
