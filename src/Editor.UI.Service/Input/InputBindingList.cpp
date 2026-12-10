#include "InputBindingList.hpp"

import Editor.Action;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::editor::ui::service;
using namespace hg;

/**/

namespace {
	Vector<InputBinding>::const_iterator find(ref<const Vector<InputBinding>> bindings_, ref<const InlineAutoArray<u32, 4>> keys_);
}

bool InputBindingList::addBinding(mref<InputBinding> binding_) {

	if (std::ranges::any_of(
		_bindings,
		[&binding_](ref<const InputBinding> stored_) {
			return std::ranges::equal(stored_.binding, binding_.binding);
		}
	)) {
		return false;
	}

	_bindings.emplace_back(::hg::move(binding_));
	return true;
}

Opt<Result<Arci<editor::Action>, engine::diag::Diagnostic>> InputBindingList::invoke(ref<const InlineAutoArray<u32, 4>> keys_) const {
	const auto binding = find(_bindings, keys_);
	if (binding == _bindings.end()) {
		return None;
	}

	return Some(binding->invoke());
}

Opt<std::pair<String, Result<Arci<editor::Action>, engine::diag::Diagnostic>>> InputBindingList::invokeLabelled(
	ref<const InlineAutoArray<u32, 4>> keys_
) const {
	const auto binding = find(_bindings, keys_);
	if (binding == _bindings.end()) {
		return None;
	}

	return Some(std::pair { String { binding->label }, binding->invoke() });
}

/**/

namespace {
	Vector<InputBinding>::const_iterator find(ref<const Vector<InputBinding>> bindings_, ref<const InlineAutoArray<u32, 4>> keys_) {
		return std::ranges::find_if(
			bindings_,
			[&keys_](ref<const InputBinding> binding_) {
				return std::ranges::equal(binding_.binding, keys_) && (binding_.condition == nullptr || binding_.condition());
			}
		);
	}
}
