#include "TextureTransformer.hpp"

#include <cassert>

#include "./Transformer/Ktx.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Graphics;
import Engine.Reflect;
import Engine.Resource;

using namespace hg::engine::graphics::loader;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	/** Evictions staged but not yet unbound; their pages still read eLoaded, so they must not count as resident. */
	struct PendingEvict {
		ptr<const SparseTexture> atlas;
		// atlases are shared by layer
		u32 layer;
		u32 mip;
		u64 ticket;
	};

	hg::concurrent::SpinMutex pendingLock {};
	Vector<PendingEvict> pendingEvicts {};
	u64 nextTicket = 1uLL;

	[[nodiscard]] bool isPending(ptr<const SparseTexture> atlas_, const u32 layer_, const u32 mip_) {
		hg::concurrent::SpinLock guard { pendingLock };
		return std::ranges::any_of(
			pendingEvicts,
			[&](const auto& e_) { return e_.atlas == atlas_ && e_.layer == layer_ && e_.mip == mip_; }
		);
	}

	[[nodiscard]] u64 addPending(ptr<const SparseTexture> atlas_, const u32 layer_, const u32 mip_) {
		hg::concurrent::SpinLock guard { pendingLock };
		pendingEvicts.push_back(PendingEvict { atlas_, layer_, mip_, nextTicket });
		return nextTicket++;
	}

	/** A reload of the mip cancels its pending evictions. */
	void cancelPending(ptr<const SparseTexture> atlas_, const u32 layer_, const u32 mip_) {
		hg::concurrent::SpinLock guard { pendingLock };
		std::erase_if(pendingEvicts, [&](const auto& e_) { return e_.atlas == atlas_ && e_.layer == layer_ && e_.mip == mip_; });
	}

	[[nodiscard]] bool hasTicket(const u64 ticket_) {
		hg::concurrent::SpinLock guard { pendingLock };
		return std::ranges::any_of(pendingEvicts, [&](const auto& e_) { return e_.ticket == ticket_; });
	}

	/** @returns true when the eviction was still pending (and is consumed now). */
	[[nodiscard]] bool takePending(const u64 ticket_) {
		hg::concurrent::SpinLock guard { pendingLock };
		return std::erase_if(pendingEvicts, [&](const auto& e_) { return e_.ticket == ticket_; }) != 0uLL;
	}

	/** Releases the atlas once every transient view of the function is gone (declared before them). */
	struct AtlasRelease {
		nmpt<const SparseTexture> atlas {};

		~AtlasRelease() {
			if (atlas != nullptr) {
				pool::GlobalResourcePool::releaseOwnedTexture(atlas);
			}
		}
	};
}

TextureTransformer::TextureTransformer(const non_owning_rptr<pool::GlobalResourcePool> pool_) :
	Transformer(),
	_pool(pool_) {}

smr<TextureResource> TextureTransformer::transpose(
	mref<request_type::type> request_,
	mref<request_type::options> options_,
	mref<std::pair<ref<storage::StorageSystem>, Arci<storage::IStorage>>> from_
) const {

	const non_owning_rptr<const assets::TextureAsset> asset = request_;
	auto view = _pool->allocateSparseTexture(
		pool::SparseTextureAllocation {
			.layers = 1uL,
			.extent = asset->getExtent(),
			.format = asset->getTextureFormat(),
			.mipLevels = { 0uL, asset->getMipLevelCount() - u32 { 1u } },
			.type = asset->getTextureType()
		}
	);

	/**/

	transformer::convertKtx(asset, std::move(from_), view.get(), _pool->device(), options_);

	/**/

	auto dst = make_cow_texture_resource(_pool->device()->graphicsQueue()->retire(), view.release());
	dst->setAssociation(asset);

	/**/

	return dst;
}

void TextureTransformer::partialTranspose(
	mref<stream_request_type::type> request_,
	mref<stream_request_type::options> options_,
	mref<std::pair<ref<storage::StorageSystem>, Arci<storage::IStorage>>> from_,
	mref<smr<TextureResource>> to_
) const {

	const auto* const asset = static_cast<non_owning_rptr<const assets::TextureAsset>>(request_->getAssociation());

	/**/

	using cow_type = resource::CopyOnWriteResource<TextureResource::value_type>;
	const auto cow = dynamic_cast<ptr<cow_type>>(to_.get());
	assert(cow != nullptr);

	const auto device = _pool->device();

	/**/

	// The published view may start above the page being (un)loaded: work on a full view, publish the resident range.
	AtlasRelease release {};
	uptr<SparseTextureView> full {};
	u32 publishedBase = 0uL;
	TextureType publishedType = TextureType::eUndefined;
	u32 base = 0uL;
	u64 ticket = 0uLL;
	{
		const auto guard = to_->acquire(resource::ResourceUsageFlag::eWrite);
		auto& loaded = guard.mut()->load();
		auto* const view = Cast<SparseTextureView>(&loaded);
		assert(view);

		auto owner = view->owner();
		release.atlas = owner;
		publishedBase = view->minMipLevel();
		publishedType = view->type();
		full = owner->makeView(
			{ view->baseLayer(), view->baseLayer() + view->layers() - 1uL },
			{ 0uL, owner->maxMipLevel() }
		);

		const auto tailFirst = owner->mipTailFirstLod();
		const auto maxMip = owner->maxMipLevel();
		const auto* const atlasPtr = static_cast<ptr<const SparseTexture>>(owner.get());
		const auto layer = full->baseLayer();
		const auto resident = [&full, tailFirst, atlasPtr, layer]() {
			// Lowest mip m with every page of [m, tail) loaded; the tail is always resident.
			auto m = tailFirst;
			while (m > 0uL) {
				auto any = false;
				auto all = not isPending(atlasPtr, layer, m - 1uL);
				for (const auto& page : full->pages()) {
					// shortcut: judges the base layer only, partial loads stream layer 0 alone today; upgrade when cube layers stream.
					if (page->layer() == full->baseLayer() && page->mipLevel() == m - 1uL) {
						any = true;
						all = all && page->memory()->state() == VirtualMemoryPageState::eLoaded;
					}
				}
				if (not(any && all)) {
					break;
				}
				--m;
			}
			return m;
		};

		if (options_.op == TextureStreamOp::eUnload) {
			// The last mip has nothing narrower to publish (no-tail atlases report tailFirst == mipLevels).
			if (options_.mip >= std::min<u32>(tailFirst, maxMip)) {
				return;
			}

			ticket = addPending(atlasPtr, layer, options_.mip);
			base = std::min<u32>(std::max<u32>(resident(), options_.mip + 1uL), maxMip);
		} else {
			cancelPending(atlasPtr, layer, options_.mip);
			transformer::convertKtxPartial(asset, std::move(from_), full.get(), device, options_);
			base = std::min<u32>(resident(), maxMip);
		}
	}

	/**/

	if (base != publishedBase) {
		// shortcut: compares against the published base only, a staged-unpublished view is not seen; upgrade when streaming stages twice per frame
		auto next = full->owner()->makeView(
			{ full->baseLayer(), full->baseLayer() + full->layers() - 1uL },
			{ base, full->owner()->maxMipLevel() }
		);
		// only an override: the atlas type is the default (a cube would trip the debug layer assert on explicit types)
		const auto type = publishedType == full->owner()->type() ? TextureType::eUndefined : publishedType;
		TextureFactory::get()->buildView(*next, TextureViewBuildOptions { .type = type });
		cow->stage(new TextureResource::value_type(next.release()));
	}

	if (options_.op == TextureStreamOp::eUnload) {
		// The evicted pages stay bound until no frame can sample them anymore; the closure's view keeps the atlas alive.
		// shortcut: the closure holds a raw asset pointer and the storage system ref; a pending eviction must not outlive the asset
		//  (the fixture drains first), upgrade when assets can unregister while streaming.
		// Two hops: the first runs after the narrower view was published, only frames begun after that are safe from mip k.
		using State = std::tuple<
			decltype(asset),
			std::remove_cvref_t<decltype(from_)>,
			uptr<SparseTextureView>,
			smr<TextureResource>,
			std::remove_cvref_t<decltype(device)>,
			std::remove_cvref_t<decltype(options_)>,
			u64
		>;

		// Hop 1 waits for the narrower view to be published, hop 2 unbinds. Never blocks the tick behind a loader's eWrite guard;
		//  re-defers instead. Blocking and unchecked while draining: the device is idle and a closed queue would re-run a defer inline.
		const auto hop = [](this auto self, State state, const bool unbind) -> void {
			auto& [asset, from, full, to, device, options, ticket] = state;
			const auto retire = device->graphicsQueue()->retire();
			const auto idle = retire->draining();

			using guard_type = decltype(to->acquire(resource::ResourceUsageFlag::eWrite));
			std::optional<guard_type> guard {};
			if (idle) {
				guard.emplace(to->acquire(resource::ResourceUsageFlag::eWrite));
			} else {
				guard.emplace();
				if (not to->try_acquire(*guard, resource::ResourceUsageFlag::eWrite)) {
					retire->defer([self, unbind, state = std::move(state)]() mutable { self(std::move(state), unbind); });
					return;
				}
			}

			// publish() retries while a guard is held: only frames begun after the narrower view is visible are safe from the mip.
			const auto covered = [&] {
				return Cast<SparseTextureView>(&guard->mut()->load())->minMipLevel() <= options.mip;
			};

			if (not unbind) {
				const auto published = idle || not hasTicket(ticket) || not covered();
				guard.reset();
				retire->defer([self, published, state = std::move(state)]() mutable { self(std::move(state), published); });
				return;
			}

			// consumed when the page was not re-requested meanwhile
			if (takePending(ticket)) {
				::hg::assertd(idle || not covered());
				transformer::unloadPartialTmp(asset, std::move(from), full.get(), device, options);
			}
			guard.reset();

			const auto atlas = full->owner();
			full.reset();
			{
				const auto dying = std::move(to);
			}
			pool::GlobalResourcePool::releaseOwnedTexture(atlas);
		};

		hop(State { asset, std::move(from_), std::move(full), std::move(to_), device, options_, ticket }, false);
	}
}

TextureTransformer::response_type::type TextureTransformer::operator()(
	mref<request_type::type> request_,
	mref<request_type::options> options_,
	cref<next_type> next_
) const {
	const auto* asset = static_cast<non_owning_rptr<const assets::Asset>>(request_);
	auto src = next_(std::move(asset), next_type::next_request_type::options {});

	/**/

	return transpose(std::move(request_), std::move(options_), std::move(src));
}

engine::resource::loader::CacheStreamResponse<engine::assets::TextureAsset>::type TextureTransformer::operator()(
	mref<stream_request_type::type> request_,
	mref<stream_request_type::options> options_,
	cref<next_type> next_
) const {

	const auto* asset = static_cast<non_owning_rptr<const assets::Asset>>(request_->getAssociation());
	auto src = next_(std::move(asset), next_type::next_request_type::options {});

	/**/

	auto cpy = request_;
	partialTranspose(std::move(request_), std::move(options_), std::move(src), cpy.into<TextureResource>());
	// return (void);
}
