#include "ResourceBase.hpp"

#include "ContentSerial.hpp"

using namespace hg::engine::resource;
using namespace hg;

ResourceBase::ResourceBase() noexcept :
    _serial(0uLL),
    _association(nullptr) {}

bool ResourceBase::isLoaded() const noexcept {
    return this->loaded() != 0x0u;
}

non_owning_rptr<const ClassMetaBase> ResourceBase::getAssociation() const noexcept {
    return _association;
}

void ResourceBase::setAssociation(const non_owning_rptr<const ClassMetaBase> association_) noexcept {
    _association = association_;
}

u64 ResourceBase::serial() const noexcept {
    return _serial.load(std::memory_order_relaxed);
}

void ResourceBase::drawSerial() noexcept {
    _serial.store(nextContentSerial(), std::memory_order_relaxed);
}
