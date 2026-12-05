#include "MaterialParameter.hpp"

using namespace hg::engine::graphics::material;
using namespace hg;

MaterialParameter::MaterialParameter(mref<uptr<MaterialParameterStorageBase>> storage_) noexcept :
	_storage(std::move(storage_)) {}

MaterialParameter::~MaterialParameter() = default;

nmpt<const MetaClass> MaterialParameter::getStorageClass() const noexcept {
	if (_storage) {
		return { _storage->getMetaClass() };
	}
	return {};
}

MaterialParameter MaterialParameter::clone() const {
	return MaterialParameter { _storage ? _storage->clone() : uptr<MaterialParameterStorageBase> {} };
}
