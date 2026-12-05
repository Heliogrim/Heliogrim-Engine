#include "Material.hpp"

#include <cassert>

#include "MaterialPrototype.hpp"

import std;

using namespace hg::engine::graphics::material;
using namespace hg;

Material::Material() noexcept :
	_guid(),
	_prototype(),
	_parameters() {}

Material::Material(
	mref<Guid> guid_,
	mref<smr<MaterialPrototype>> prototype_,
	mref<Vector<MaterialParameter>> parameters_
) noexcept :
	_guid(std::move(guid_)),
	_prototype(std::move(prototype_)),
	_parameters(std::move(parameters_)) {}

Material::~Material() = default;

Guid Material::getGuid() const noexcept {
	return _guid;
}

smr<MaterialPrototype> Material::getPrototype() const noexcept {
	return _prototype;
}

cref<Vector<MaterialParameter>> Material::getParameters() const noexcept {
	return _parameters;
}

bool Material::hasParam(string_view name_) const noexcept {
	return findParam(name_) != None;
}

uptr<Material> Material::clone() const {
	auto params = Vector<MaterialParameter> {};
	params.reserve(_parameters.size());
	for (const auto& param : _parameters) {
		params.push_back(param.clone());
	}
	return make_uptr<Material>(Guid { _guid }, smr<MaterialPrototype> { _prototype }, std::move(params));
}

Opt<ParameterIdentifier> Material::findParam(const string_view name_) const noexcept {

	if (_prototype == nullptr) {
		return None;
	}

	const auto& mpp = _prototype->getParameters();
	const auto iter = std::ranges::find(
		mpp,
		name_,
		[](ref<const MaterialPrototypeParameter> param_) {
			return param_.getName();
		}
	);

	// a material built against another prototype revision may hold fewer parameters than the prototype names
	const auto index = static_cast<size_t>(std::distance(mpp.begin(), iter));
	if (iter == mpp.end() || index >= _parameters.size()) {
		return None;
	}

	return SomeVal(ParameterIdentifier { static_cast<u16>(index) });
}
