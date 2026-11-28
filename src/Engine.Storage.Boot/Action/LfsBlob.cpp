#include "LfsBlob.hpp"

import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import Engine.Pedantic.Resource;
import Engine.Resource.Blob;
import Engine.Storage.Action;

using namespace hg::engine::storage;
using namespace hg::engine::resource;
using namespace hg;

namespace {
	// Null when the io thread cannot open the file.
	[[nodiscard]] Rc<Blob> openBlob(
		ref<Context> ctx_,
		ref<const Arci<system::LocalFileStorage>> storage_,
		const engine::io::IoOpenMode mode_
	);

	[[nodiscard]] Result<IoResourceAccessor<const Blob>, Query::acq_error_type> resolveQuery(
		ref<Context> ctx_,
		ref<const Arci<system::LocalFileStorage>> storage_,
		const engine::io::IoOpenMode mode_
	);
}

Result<IoResourceAccessor<Blob>, Mutation::acq_error_type> engine::storage::resolveStaticLfsVoid2LfsBlobMutation(
	ref<Context> ctx_,
	cref<Arci<system::LocalFileStorage>> storage_
) {
	using resolve_type = std::function<ref<Blob>(ResourceAccessMode)>;
	using resource_type = decltype(ExclusiveIoResource { std::declval<resolve_type>() });

	/**/

	auto value = openBlob(ctx_, storage_, engine::io::IoOpenMode::eReadWrite);
	if (value == nullptr) {
		return Unexpected<Mutation::acq_error_type> { AccessError { "Failed to open file for mutation." } };
	}

	auto cachedValue = ctx_.objectStore.add(
		clone(storage_).into<IStorage>(),
		move(value),
		std::addressof(*storage_->_lfsPath.native().data())
	);

	/**/

	auto resolver = [_obj = move(cachedValue)](ResourceAccessMode) mutable -> ref<Blob> {
		return *_obj;
	};

	/**/

	auto resource = Rc<resource_type>::create(move(resolver));
	auto storedResource = ctx_.accessStore.add(clone(storage_).into<IStorage>(), hg::move(resource));

	/**/

	return Expected(storedResource->acquireReadWrite());
}

void engine::storage::releaseStaticLfsBlobMutation(
	ref<Context> ctx_,
	cref<Arci<system::LocalFileStorage>> storage_,
	mref<IoResourceAccessor<resource::Blob>> accessor_
) {
	auto deferred = ctx_.accessStore.drop(clone(storage_).into<IStorage>());
	ctx_.objectStore.invalidate(clone(storage_).into<IStorage>());

	::hg::forward<decltype(accessor_)>(accessor_).reset();
	::hg::discard(::hg::move(deferred));
}

/**/

Result<IoResourceAccessor<const Blob>, Query::acq_error_type> engine::storage::resolveStaticLfsVoid2LfsBlobQuery(
	ref<Context> ctx_,
	cref<Arci<system::LocalFileStorage>> storage_
) {
	return resolveQuery(ctx_, storage_, engine::io::IoOpenMode::eRead);
}

Result<IoResourceAccessor<const Blob>, Query::acq_error_type> engine::storage::resolveStaticLfsVoid2LfsBlobPackQuery(
	ref<Context> ctx_,
	ref<const Arci<system::LocalFileStorage>> storage_
) {
	return resolveQuery(ctx_, storage_, engine::io::IoOpenMode::eUnbuffered);
}

void engine::storage::releaseStaticLfsBlobQuery(
	[[maybe_unused]] ref<Context> ctx_,
	[[maybe_unused]] cref<Arci<system::LocalFileStorage>> storage_,
	mref<IoResourceAccessor<const resource::Blob>> accessor_
) {
	// Note: The shared resource owns the object and dies with its last accessor.
	::hg::forward<decltype(accessor_)>(accessor_).reset();
}

/**/

namespace {
	Rc<Blob> openBlob(ref<Context> ctx_, ref<const Arci<system::LocalFileStorage>> storage_, const engine::io::IoOpenMode mode_) {

		// Note: Loaded once; a stop racing past this check fails `open` or the size request and lands in AccessError.
		const auto io = ctx_.io;
		if (io == nullptr || not io->running()) {
			auto blob = Rc<LfsSyncBlob>::create(clone(storage_->_lfsPath));
			if (blob->size() < 0LL) {
				return nullptr;
			}
			return blob;
		}

		// Blocking on the io thread from an affine thread would stall its own drain loop.
		::hg::assertd(engine::async::AffineThread::current() == nullptr);

		auto opened = await(io->open(static_cast<std::filesystem::path>(storage_->_lfsPath), mode_));
		if (not opened.has_value()) {
			return nullptr;
		}

		// Note: One queue per blob; the blob owns it and releases it with the file.
		auto blob = Rc<IoFileBlob>::create(
			*io,
			::hg::move(opened).value(),
			io->createQueue(engine::io::IoPriority::eNormal),
			static_cast<std::filesystem::path>(storage_->_lfsPath)
		);
		if (blob->size() < 0LL) {
			return nullptr;
		}
		return blob;
	}

	Result<IoResourceAccessor<const Blob>, Query::acq_error_type> resolveQuery(
		ref<Context> ctx_,
		ref<const Arci<system::LocalFileStorage>> storage_,
		const engine::io::IoOpenMode mode_
	) {
		auto value = openBlob(ctx_, storage_, mode_);
		if (value == nullptr) {
			return Unexpected<Query::acq_error_type> { AccessError { "Failed to open file for query." } };
		}

		return Expected(
			acquireSharedReadonly(
				[_obj = move(value)](ResourceAccessMode) -> ref<const Blob> {
					return *_obj;
				}
			)
		);
	}
}
