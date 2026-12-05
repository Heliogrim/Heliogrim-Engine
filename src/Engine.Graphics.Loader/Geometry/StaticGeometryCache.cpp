#include "StaticGeometryCache.hpp"

#include <Engine.Graphics.Loader/Cache/GlobalCacheCtrl.hpp>
#include <Engine.Graphics.Loader/Cache/GlobalResourceCache.hpp>

using namespace hg::engine::graphics::loader;
using namespace hg;

StaticGeometryCache::StaticGeometryCache(const non_owning_rptr<cache::GlobalCacheCtrl> cacheCtrl_) :
    Cache(),
    _cacheCtrl(cacheCtrl_) {}

StaticGeometryCache::response_type::type StaticGeometryCache::operator()(
    mref<request_type::type> request_,
    mref<request_type::options> options_,
    cref<next_type> next_
) const {

    const AssetGuid guid = request_->getAssetGuid();
    const auto query = _cacheCtrl->cache()->query(guid);
    if (query == cache::QueryResultType::eHit) {
        auto reload = false;
        {
            auto lck = concurrent::SpinLock { _reload->mtx };
            if (const auto it = ::std::ranges::find(_reload->guids, guid); it != _reload->guids.end()) {
                _reload->guids.erase(it);
                reload = true;
            }
        }

        if (reload) {
            // A throwing next_ loses the mark (consumed above, before the build).
            // The fresh value is built into a never-published resource and moved onto the cached one (same identity).
            auto fresh = next_(::std::move(request_), ::std::move(options_));
            auto cached = (smr<resource::ResourceBase> { query.value() }).into<StaticGeometryResource>();
            using cow_type = resource::CopyOnWriteResource<StaticGeometryResource::value_type>;
            const auto dst = dynamic_cast<ptr<cow_type>>(cached.get());
            const auto src = dynamic_cast<ptr<cow_type>>(fresh.get());
            if (fresh.empty()) {
                return cached;
            }
            ::hg::assertd(dst != nullptr && src != nullptr);
            dst->stage(src->detach());
            return cached;
        }

        return (smr<resource::ResourceBase> { query.value() }).into<StaticGeometryResource>();
    }

    {
        // A stale mark must not reload the entry a later load stores.
        auto lck = concurrent::SpinLock { _reload->mtx };
        std::erase(_reload->guids, guid);
    }

    auto prevResponse = next_(std::move(request_), std::move(options_));

    if (not prevResponse.empty()) {
        _cacheCtrl->cache()->store(guid, smr<StaticGeometryResource> { prevResponse }.into<resource::ResourceBase>());
    }

    return prevResponse;
}

void StaticGeometryCache::invalidate(ref<const AssetGuid> guid_) {
    auto lck = concurrent::SpinLock { _reload->mtx };
    if (::std::ranges::find(_reload->guids, guid_) == _reload->guids.end()) {
        _reload->guids.push_back(guid_);
    }
}
