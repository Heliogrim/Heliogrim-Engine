module;

module Engine.Accel.Lang;

import std;

using namespace hg::engine::accel::lang;
using namespace hg;

ir::Module ir::slice(ref<const Module> mod_, std::span<const String> requiredOutputIds_) {
	if (requiredOutputIds_.empty()) {
		return mod_;
	}

	const auto& bindings = mod_.bindings;
	Vector<bool> dropped(bindings.size(), false);
	Vector<bool> keep(bindings.size(), false);
	for (auto i = 0uz; i < bindings.size(); ++i) {
		const auto required = std::ranges::find(requiredOutputIds_, bindings[i].id) != requiredOutputIds_.end();
		dropped[i] = not bindings[i].input && not required;
		keep[i] = not bindings[i].input && required;
		if (bindings[i].bindClass == BindClass::eWorkgroup) {
			// shared memory is neither an interface output nor droppable
			dropped[i] = false;
			keep[i] = true;
		}
	}

	const auto main = std::ranges::find_if(
		mod_.functions,
		[](ref<const FunctionDecl> fn_) { return fn_.name == "main" && fn_.body.has_value(); }
	);
	if (main == mod_.functions.end()) {
		CompactPlan plan {};
		for (auto i = 0uz; i < bindings.size(); ++i) {
			plan.bindingUses.emplace_back(static_cast<u32>(i));
			if (keep[i]) {
				plan.bindings.emplace_back(static_cast<u32>(i));
			}
		}
		return compact(mod_, plan).mod;
	}

	Slicer slicer { mod_, dropped };
	for (auto f = 0uz; f < mod_.functions.size(); ++f) {
		slicer.collect(static_cast<u32>(f));
	}
	slicer.purity();
	return compact(mod_, slicer.reach(static_cast<u32>(main - mod_.functions.begin()), keep)).mod;
}
