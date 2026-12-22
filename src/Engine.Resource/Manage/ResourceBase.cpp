module;

module Engine.Resource;

import Engine.Assets.Type;
import Engine.Common;
import Engine.Reflect;

using namespace hg::engine::resource;
using namespace hg;

engine::resource::ResourceBase::ResourceBase() noexcept :
    _serial(0uLL),
    _association(nullptr) {}

bool engine::resource::ResourceBase::isLoaded() const noexcept {
    return this->loaded() != 0x0u;
}

non_owning_rptr<const ClassMetaBase> engine::resource::ResourceBase::getAssociation() const noexcept {
    return _association;
}

void engine::resource::ResourceBase::setAssociation(const non_owning_rptr<const ClassMetaBase> association_) noexcept {
    _association = association_;
}

u64 engine::resource::ResourceBase::serial() const noexcept {
    return _serial.load(std::memory_order_relaxed);
}

void engine::resource::ResourceBase::drawSerial() noexcept {
    _serial.store(nextContentSerial(), std::memory_order_relaxed);
}
