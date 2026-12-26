#include "MaterialFunctionSet.hpp"

import Engine.Asserts;
import std;

using namespace hg::engine::accel;
using namespace hg;

MaterialFunctionSet::MaterialFunctionSet(mref<smr<const lang::ir::Module>> module_) :
	_module(std::move(module_)),
	_hash(0uLL) {
	::hg::assertd(static_cast<bool>(_module));
	_hash = lang::ir::contentHash(*_module);
}

ref<const lang::ir::Module> MaterialFunctionSet::module() const noexcept {
	return *_module;
}

u64 MaterialFunctionSet::hash() const noexcept {
	return _hash;
}

bool MaterialFunctionSetRef::operator==(ref<const MaterialFunctionSetRef> other_) const noexcept {
	return set->hash() == other_.set->hash();
}
