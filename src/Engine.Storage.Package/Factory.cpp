#include "Factory.hpp"

#include "Diagnostic/Codes.hpp"
#include "Load.hpp"

import Engine.Asserts;
import Engine.Resource.Package;

using namespace hg::engine::storage::package;
using namespace hg::engine::resource;
using namespace hg;

namespace {
	template <typename PackageType, typename BlobType>
	[[nodiscard]] Result<PackageType, PackageError> reconstruct(ref<BlobType> blob_, ref<bool> fellBack_);

	void warnSlotFallback(ref<const String> blobName_, ref<engine::diag::DiagnosticSink> sink_);

	template <typename PackageType_>
	void warnUnknownTypes(ref<const PackageType_> package_, ref<const String> blobName_, ref<engine::diag::DiagnosticSink> sink_);

	template <class PackageType_>
	[[nodiscard]] Result<PackageType_, engine::diag::Diagnostics> reject(
		ref<const PackageError> error_,
		mref<String> blobName_,
		ref<engine::diag::DiagnosticSink> sink_
	);
}

/**/

PackageHeader engine::storage::package::make_package_header() noexcept {

	auto packGuid = PackageGuid {};
	GuidGenerate(packGuid);

	Array<_::byte, 16> netGuid {};
	packGuid.hostToNetwork(netGuid);

	return PackageHeader {
		.magicBytes = PackageMagicBytes,
		.magicVersion = PackageMagicVersion[0],
		.endianness = PackageEndianness::eBigEndian,
		.version = currentPackageVersion,
		// TODO: Check whether this is correct !?!
		.guid = netGuid,
		.compression = PackageCompression::eNone,
		.__reserved__ = {},
		.packageSize = 0uLL,
		.inflatedSize = 0uLL,
		.indexOffset = 0uLL,
		.indexSize = 0uLL,
		.metaOffset = 0uLL,
		.metaSize = 0uLL,
		.compDataOffset = 0uLL,
		.compDataSize = 0uLL
	};
}

PackageFooter engine::storage::package::make_package_footer() noexcept {
	return PackageFooter {
		.crc32 = {},
		.__reserved__ = {},
		.magicBytes = PackageMagicBytes,
		.magicVersion = PackageMagicVersion[0],
		.endianess = PackageEndianness::eBigEndian
	};
}

ReadonlyPackage engine::storage::package::make_readonly_package(ref<const Blob> blob_) noexcept {

	auto header = make_package_header();
	auto linker = ReadonlyPackageLinker { blob_, {} };
	auto footer = make_package_footer();

	/**/

	return ReadonlyPackage { ::hg::move(header), ::hg::move(linker), ::hg::move(footer) };
}

ReadWritePackage engine::storage::package::make_read_write_package(ref<Blob> blob_) noexcept {

	auto header = make_package_header();
	auto linker = ReadWritePackageLinker { blob_ };
	auto footer = make_package_footer();

	/**/

	return ReadWritePackage { ::hg::move(header), ::hg::move(linker), ::hg::move(footer) };
}

Result<ReadonlyPackage, PackageError> engine::storage::package::reconstruct_readonly_package(ref<const Blob> blob_) {
	auto fellBack = false;
	return reconstruct<ReadonlyPackage>(blob_, fellBack);
}

Result<ReadWritePackage, PackageError> engine::storage::package::reconstruct_read_write_package(ref<Blob> blob_) {
	auto fellBack = false;
	return reconstruct<ReadWritePackage>(blob_, fellBack);
}

Result<ReadonlyPackage, engine::diag::Diagnostics> engine::storage::package::open_readonly_package(
	ref<const Blob> blob_,
	String blobName_,
	ref<engine::diag::DiagnosticSink> sink_
) {
	auto fellBack = false;
	auto opened = reconstruct<ReadonlyPackage>(blob_, fellBack);
	if (not opened.has_value()) {
		return reject<ReadonlyPackage>(opened.error(), ::hg::move(blobName_), sink_);
	}

	if (fellBack) {
		warnSlotFallback(blobName_, sink_);
	}

	warnUnknownTypes<ReadonlyPackage>(opened.value(), blobName_, sink_);
	return Result<ReadonlyPackage, engine::diag::Diagnostics>::expected(::hg::move(opened).value());
}

Result<ReadWritePackage, engine::diag::Diagnostics> engine::storage::package::open_read_write_package(
	ref<Blob> blob_,
	String blobName_,
	ref<engine::diag::DiagnosticSink> sink_
) {
	auto fellBack = false;
	auto opened = reconstruct<ReadWritePackage>(blob_, fellBack);
	if (not opened.has_value()) {
		return reject<ReadWritePackage>(opened.error(), ::hg::move(blobName_), sink_);
	}

	if (fellBack) {
		warnSlotFallback(blobName_, sink_);
	}

	warnUnknownTypes<ReadWritePackage>(opened.value(), blobName_, sink_);
	return Result<ReadWritePackage, engine::diag::Diagnostics>::expected(::hg::move(opened).value());
}

/**/

namespace {
	template <typename PackageType, typename BlobType>
	Result<PackageType, PackageError> reconstruct(ref<BlobType> blob_, ref<bool> fellBack_) {

		if (not isV1Package(blob_)) {

			auto active = readActiveSlot(blob_);
			if (not active.has_value()) {
				return Result<PackageType, PackageError>::unexpected(active.error());
			}

			// Note: No footer and no whole-file or per-archive crc, the slot and index crcs vouch for the structure.
			const auto make = [](auto& slotState_, auto&& linker_) {
				const auto& slot = slotState_.slot;
				return Result<PackageType, PackageError>::expected(
					PackageType {
						PackageHeader { slot.header },
						::hg::move(linker_),
						make_package_footer(),
						engine::resource::package::SlotState { slot.sequence, slot.liveBytes, slot.crc32, slotState_.index }
					}
				);
			};

			auto linker = readLinker(blob_, active.value());
			if (linker.has_value()) {
				return make(active.value(), linker.value());
			}

			// The newest slot's index is bad: the older generation opens when it passes its own checks.
			if (auto older = readFallbackSlot(blob_, active.value()); older.has_value()) {
				if (auto olderLinker = readLinker(blob_, older.value()); olderLinker.has_value()) {
					fellBack_ = true;
					return make(older.value(), olderLinker.value());
				}
			}
			return Result<PackageType, PackageError>::unexpected(linker.error());
		}

		/**/

		auto header = readHeader(blob_);
		if (not header.has_value()) {
			return Result<PackageType, PackageError>::unexpected(header.error());
		}

		auto linker = readLinker(blob_, header.value());
		if (not linker.has_value()) {
			return Result<PackageType, PackageError>::unexpected(linker.error());
		}

		auto footer = readFooter(blob_, header.value());
		if (not footer.has_value()) {
			return Result<PackageType, PackageError>::unexpected(footer.error());
		}

		// Note: Structure first, the checksum only vouches for a structurally sound package.
		auto verified = verifyChecksum(blob_, header.value(), footer.value());
		if (not verified.has_value()) {
			return Result<PackageType, PackageError>::unexpected(verified.error());
		}

		return Result<PackageType, PackageError>::expected(
			PackageType { ::hg::move(header).value(), ::hg::move(linker).value(), ::hg::move(footer).value() }
		);
	}

	void warnSlotFallback(ref<const String> blobName_, ref<engine::diag::DiagnosticSink> sink_) {
		sink_.emit(
			engine::diag::Diagnostic::warning(
				codes::sto("package-slot-fallback"),
				"the newest package slot has a bad index; the package opened on the older generation"
			).at(engine::diag::ByteOffset { blobName_, 0uLL, 2uLL * engine::resource::packageSlotSize })
		);
	}

	template <typename PackageType_>
	void warnUnknownTypes(ref<const PackageType_> package_, ref<const String> blobName_, ref<engine::diag::DiagnosticSink> sink_) {

		if (package_.getHeader().version < 2uLL) {
			return;
		}

		constexpr auto entrySize = static_cast<u64>(sizeof(engine::resource::package::IndexedV2));
		const auto indexOffset = package_.getHeader().indexOffset;

		// shortcut: located at the index start, hash-map order is not index order; upgrade when entry positions are kept.
		for (const auto& [guid, archive] : package_.getLinker()) {
			if (isKnownArchiveType(archive.header.type)) {
				continue;
			}

			sink_.emit(
				engine::diag::Diagnostic::warning(
					codes::sto("archive-type-unknown"),
					"index entry with an archive type this build does not know; the archive is unavailable"
				).at(engine::diag::ByteOffset { blobName_, indexOffset, entrySize })
			);
		}
	}

	template <class PackageType_>
	Result<PackageType_, engine::diag::Diagnostics> reject(
		ref<const PackageError> error_,
		mref<String> blobName_,
		ref<engine::diag::DiagnosticSink> sink_
	) {
		auto diagnostic = toDiagnostic(error_, ::hg::move(blobName_));
		auto copy = diagnostic;
		sink_.emit(::hg::move(diagnostic));

		auto out = engine::diag::Diagnostics {};
		out.push_back(::hg::move(copy));
		return Result<PackageType_, engine::diag::Diagnostics>::unexpected(::hg::move(out));
	}
}
