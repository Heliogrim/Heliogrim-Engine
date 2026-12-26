#include "TransientCache.hpp"

#include "CacheResult.hpp"
#include "ModelBatch.hpp"

using namespace hg::engine::graphics::cache;
using namespace hg::engine::graphics;
using namespace hg;

TransientCache::TransientCache() :
    _mapping() {}

TransientCache::TransientCache(mref<this_type> other_) noexcept :
    _mapping(std::move(other_._mapping)) {}

TransientCache::~TransientCache() {
    tidy();
}

ref<TransientCache::this_type> TransientCache::operator=(mref<this_type> other_) noexcept {

    if (std::addressof(other_) != this) {
        _mapping = std::move(other_._mapping);
    }

    return *this;
}

void TransientCache::tidy() {
    for (auto& entry : _mapping) {
        // Pointers handed out by get() dangle after this.
        delete entry.second;
    }
    _mapping.clear();
}

CacheResult TransientCache::get(cref<std::ptrdiff_t> key_, ref<ptr<ModelBatch>> dst_) {
    const auto it { _mapping.find(key_) };

    if (it != _mapping.end()) {
        dst_ = it->second;
        return CacheResult::eHit;
    }

    return CacheResult::eMiss;
}

void TransientCache::insert(cref<std::ptrdiff_t> key_, mref<ptr<ModelBatch>> obj_) {

    const auto it { _mapping.find(key_) };
    if (it != _mapping.end()) {
        // Pointers handed out by get() dangle after this.
        delete it->second;
    }

    _mapping.insert_or_assign(key_, std::move(obj_));
}

void TransientCache::remove(cref<std::ptrdiff_t> key_) {

    const auto it { _mapping.find(key_) };

    if (it == _mapping.end()) {
        return;
    }

    it->second = nullptr;

    _mapping.erase(it);
}

void TransientCache::remove(cref<std::ptrdiff_t> key_, const bool tidy_) {

    const auto it { _mapping.find(key_) };

    if (it == _mapping.end()) {
        return;
    }

    // With `tidy_` pointers handed out by get() dangle; without it the object is not deleted here.
    if (tidy_) {
        delete it->second;
    }
    it->second = nullptr;

    _mapping.erase(it);
}
