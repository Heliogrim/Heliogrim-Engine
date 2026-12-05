#include "TextureResource.hpp"

#include "SparseTextureView.hpp"
#include "../Pool/GlobalResourcePool.hpp"

import Engine.Common;
import Engine.Resource;

using namespace hg::engine::graphics;
using namespace hg;

smr<TextureResource> hg::engine::graphics::make_cow_texture_resource(
	sptr<resource::RetireSink> sink_,
	ptr<TextureLikeObject> view_
) {
	using derived_type = resource::CopyOnWriteResource<TextureResource::value_type>;
	return make_smr<TextureResource, derived_type>(
		new derived_type(
			::std::move(sink_),
			new TextureResource::value_type(view_),
			[](ptr<TextureResource::value_type> value_) {
				// The atlas owner is found before the view dies; the pool is found from the atlas, not a singleton (tests own private pools).
				// shortcut: frees the atlas with any view; valid only while one view per atlas, upgrade (live-view count) before T12
				nmpt<const SparseTexture> atlas {};
				if (const auto* const sparse = Cast<SparseTextureView>(value_->get()); sparse != nullptr) {
					atlas = sparse->owner();
				}
				delete value_->get();
				delete value_;
				if (atlas != nullptr) {
					pool::GlobalResourcePool::releaseOwnedTexture(atlas);
				}
			}
		)
	);
}
