#include "PackArchive.hpp"

#include "WindowedArchive.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Pedantic.Resource;
import Engine.Reflect;
import Engine.Resource.Archive;
import Engine.Storage.Action;

using namespace hg::engine::storage;
using namespace hg::engine::resource;
using namespace hg;

Result<
	IoResourceAccessor<Archive>,
	Mutation::acq_error_type
> engine::storage::resolveStaticArchPack2ArchMutation(
	ref<Context> ctx_,
	cref<Arci<system::ArchiveStorage>> storage_,
	cref<IoResourceAccessor<ReadWritePackage>> accessor_
) {
	using resolve_readonly_type = std::function<ref<StorageReadonlyArchive>(ResourceAccessMode)>;
	using resolve_read_write_type = std::function<ref<Archive>(ResourceAccessMode)>;

	using resource_type = decltype(ExclusiveIoResource {
		std::declval<resolve_read_write_type>(),
		std::declval<resolve_readonly_type>()
	});

	/**/

	const auto archiveGuid = storage_->getArchiveGuid();
	::hg::assertd(archiveGuid != ArchiveGuid {});

	auto& linker = accessor_->getLinker();
	auto linked = linker.get(archiveGuid);

	/**/

	auto value = Rc<PackageReadWriteArchive> {};
	if (linked == None) {
		auto& nextLinked = linker.add({ .type = ArchiveType::eUndefined, .guid = archiveGuid });
		value = Rc<PackageReadWriteArchive>::create(accessor_.get(), nextLinked);

	} else {
		if (not isKnownArchiveType(linked->header.type)) {
			return Unexpected<Mutation::acq_error_type> { AccessError { "Archive type is unknown to this engine." } };
		}

		value = Rc<PackageReadWriteArchive>::create(accessor_.get(), linked.value());
		value->preload(linked->data.size);
		value->setType(linked->header.type);
	}

	// Warning: Experimental control-flow
	auto cachedValue = ctx_.objectStore.add(
		// Attention: Attach object to parent (Package Storage) invalidation cycle.
		//clone(storage_).into<IStorage>(),
		storage_->getBacking(),
		::hg::move(value),
		std::addressof(accessor_.get())
	);

	/**/

	auto resolveReadonly = [](ResourceAccessMode) -> ref<StorageReadonlyArchive> {
		::hg::panic();
	};
	auto resolveReadWrite = [_obj = hg::move(cachedValue)](ResourceAccessMode) mutable -> ref<Archive> {
		return *_obj;
	};

	/**/

	auto resource = Rc<resource_type>::create(::hg::move(resolveReadWrite), ::hg::move(resolveReadonly));
	auto storedResource = ctx_.accessStore.add(clone(storage_).into<IStorage>(), ::hg::move(resource));

	/**/

	return Expected(storedResource->acquireReadWrite());
}

void engine::storage::releaseStaticPackArchMutation(
	ref<Context> ctx_,
	cref<Arci<system::ArchiveStorage>> storage_,
	mref<IoResourceAccessor<resource::Archive>> accessor_
) {
	auto deferred = ctx_.accessStore.drop(clone(storage_).into<IStorage>());
	ctx_.objectStore.invalidate(clone(storage_).into<IStorage>());

	/**/

	if (IsType<PackageReadWriteArchive>(accessor_.get())) {

		auto& packArch = static_cast<ref<PackageReadWriteArchive>>(accessor_.get());
		if (packArch.getLinked().data.size <= streamsize {}) {
			// nextLinked.changes;
			packArch.getLinked().changes.emplace_back(
				package::ArchiveDeltaAdd {
					.where = streamoff {},
					.sizedData = packArch
				}
			);

		} else {
			// maybeLinked.changes;
			packArch.getLinked().changes.emplace_back(
				package::ArchiveDeltaReplace {
					.where = streamoff {},
					.byteCount = packArch.getLinked().data.size,
					.withSizedData = packArch
				}
			);
		}

	}

	/**/

	::hg::forward<decltype(accessor_)>(accessor_).reset();
	::hg::discard(::hg::move(deferred));
}

/**/

Result<
	IoResourceAccessor<StorageReadonlyArchive>,
	Query::acq_error_type
> engine::storage::resolveStaticArchPack2ArchQuery(
	[[maybe_unused]] ref<Context> ctx_,
	cref<Arci<system::ArchiveStorage>> storage_,
	cref<IoResourceAccessor<const ReadonlyPackage>> accessor_
) {
	const auto archiveGuid = storage_->getArchiveGuid();
	::hg::assertd(archiveGuid != ArchiveGuid {});

	auto& linker = accessor_->getLinker();
	auto linked = linker.get(archiveGuid);

	/**/

	if (linked == None) {
		return Unexpected<Query::acq_error_type> { AccessError { "Requested archive does not exist within package." } };
	}

	if (not isKnownArchiveType(linked->header.type)) {
		return Unexpected<Query::acq_error_type> { AccessError { "Archive type unknown to this build (STO0005)." } };
	}

	/**/

	const auto contentOffset = ::hg::engine::resource::package::computeContentBase(accessor_->getHeader());
	const auto& source = linker.getStorage();
	// Relative to the content, so a corrupt offset cannot overflow the absolute base.
	if (not windowFits(static_cast<streamsize>(source.size()) - contentOffset, linked->data.offset, linked->data.size)) {
		return Unexpected<Query::acq_error_type> { AccessError { "Archive range exceeds its package." } };
	}

	auto value = Rc<WindowedArchive>::create(source, contentOffset + linked->data.offset, linked->data.size);
	value->archive.setType(linked->header.type);

	/**/

	// Note: Resolvers are invoked const; keep a mutable alias next to the owning handle.
	const auto obj = std::addressof(value->archive);
	auto resolveReadonly = [_owner = hg::move(value), obj](ResourceAccessMode) -> ref<StorageReadonlyArchive> {
		return *obj;
	};
	auto resolveReadWrite = [](ResourceAccessMode) -> ref<StorageReadWriteArchive> {
		::hg::panic();
	};

	return Expected(acquireSharedReadonly(::hg::move(resolveReadWrite), ::hg::move(resolveReadonly)));
}

void engine::storage::releaseStaticPackArchQuery(
	[[maybe_unused]] ref<Context> ctx_,
	[[maybe_unused]] cref<Arci<system::ArchiveStorage>> storage_,
	mref<IoResourceAccessor<resource::StorageReadonlyArchive>> accessor_
) {
	// Note: The shared resource owns the object and dies with its last accessor.
	::hg::forward<decltype(accessor_)>(accessor_).reset();
}
