#include "DataLayoutReflect.hpp"

#include <cassert>

using namespace hg::engine::serialization;
using namespace hg;

DataLayoutReflect::DataLayoutReflect() :
    _ipc(nullptr),
    _ipd(nullptr),
    _rclass(nullptr) {}

DataLayoutReflect::~DataLayoutReflect() noexcept = default;

ptr<ClassMetaBase> DataLayoutReflect::instantiate() const {
    return nullptr;
}

void DataLayoutReflect::destroy(mref<ptr<ClassMetaBase>> obj_) const {
}

void DataLayoutReflect::constructInPlace(const ptr<void> dst_) const {
    _ipc(dst_);
}

void DataLayoutReflect::destroyInPlace(const ptr<void> dst_) const {
    _ipd(dst_);
}

bool DataLayoutReflect::hasClass() const noexcept {
    return _rclass != nullptr;
}

non_owning_rptr<const MetaClass> DataLayoutReflect::getClass() const noexcept {
    return _rclass;
}
