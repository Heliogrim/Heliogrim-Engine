#include "ImportRecord.hpp"
#include "ImportRecord.Structured.hpp"

#include "../Diagnostic/Codes.hpp"

import Engine.Assets;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Resource.Archive;
import Engine.Serialization;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	extern const String typeKey;
}

Result<engine::resource::BufferArchive, engine::diag::Diagnostic> hg::editor::import::writeRecord(ref<const ImportRecord> record_) {
	if (record_.readOnly) {
		// shortcut: becomes CommitError eRefused when W03.10 lands
		return Unexpected<engine::diag::Diagnostic> {
			engine::diag::Diagnostic::error(codes::imp("record-read-only"), "the import record loaded read-only and cannot be saved")
		};
	}

	const auto textual = [](ref<const FileStamp> stamp_) { return stamp_.path.toUtf8().has_value(); };
	if (not textual(record_.source) || not std::ranges::all_of(record_.dependencies, textual)) {
		return Unexpected<engine::diag::Diagnostic> {
			engine::diag::Diagnostic::error(
				codes::imp("record-unreadable"),
				"a source path of the import record is not valid UTF-8 and cannot be saved"
			)
		};
	}

	auto copy = record_;
	copy.storedVersion = ImportRecord::version;
	auto archive = engine::resource::BufferArchive {};
	archive.setType(engine::resource::ArchiveType::eSerializedStructure);

	{
		auto structured = engine::serialization::StructuredArchive { archive };
		engine::serialization::access::Structure<ImportRecord>::serialize(copy, structured.insertRootSlot().intoStruct());
	}
	return archive;
}

Result<ImportRecord, engine::diag::Diagnostic> hg::editor::import::readRecord(ref<engine::resource::Archive> archive_) {
	const auto unreadable = [](const std::string_view why_) {
		return Unexpected<engine::diag::Diagnostic> {
			engine::diag::Diagnostic::error(codes::imp("record-unreadable"), std::string { why_ })
		};
	};

	auto ctx = engine::serialization::LoadContext { static_cast<u64>(std::max(archive_.totalSize(), 0LL)) };
	const auto valid = engine::serialization::validate(archive_, 0LL, ctx).has_value();
	archive_.seek(0LL);
	if (not valid || ctx.failed()) {
		return unreadable("malformed import record");
	}

	const auto root = engine::serialization::RootScopedSlot {
		archive_, engine::serialization::ScopedSlotStateFlag::eClean, &ctx
	}.asStruct();

	if (ctx.failed() || not root.hasRecordSlot(typeKey)) {
		return unreadable("not an import record");
	}
	auto type = u64 { 0 };
	root.getSlot<u64>(typeKey) >> type;
	if (type != "ImportRecord"_typeId.data) {
		return unreadable("unexpected record type");
	}

	auto record = ImportRecord {};
	const auto ok = hydrateRecord(root, record);
	if (ctx.failed() || not ok) {
		return unreadable("truncated or malformed import record");
	}
	return record;
}

/**/

namespace {
	const String typeKey = String { engine::serialization::Symbols::Type.str };
}
