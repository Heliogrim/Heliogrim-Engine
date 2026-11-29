#include "TextureViewOf.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

/* compile and fill threads race the lazy build; two builds would leak a view or destroy one already bound */
static constinit concurrent::SpinMutex viewBuildLock {};

u64 render::graph::viewOf(const nmpt<graphics::TextureLikeObject> image_) {
	auto view = VkImageView { nullptr };
	const auto factory = graphics::TextureFactory::get();
	const auto guard = concurrent::SpinLock { viewBuildLock };
	switchType(
		image_.get(),
		[&](const ptr<graphics::Texture> texture_) {
			if (not texture_->vkView() && factory != nullptr) {
				factory->buildView(*texture_);
			}
			view = texture_->vkView();
		},
		[&](const ptr<graphics::TextureView> view_) {
			if (not view_->owner()->vkView() && factory != nullptr) {
				factory->buildView(*view_->owner());
			}
			view = view_->owner()->vkView();
		},
		[&](const ptr<graphics::SparseTexture> texture_) {
			if (not texture_->_vkImageView && factory != nullptr) {
				factory->buildView(*texture_);
			}
			view = texture_->_vkImageView;
		},
		[&](const ptr<graphics::SparseTextureView> view_) {
			if (not view_->vkImageView() && factory != nullptr) {
				// the view is a lazily built cache on the texture, not its content
				factory->buildView(*view_);
			}
			view = view_->vkImageView();
		}
	);
	return std::bit_cast<u64>(view);
}
