#pragma once

#include "../Scene/NeutralScene.hpp"
#include "../Settings/ImportSettings.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets;
import Engine.Common;
import Engine.Crypto;
import Engine.Diagnostics;
import Engine.Filesystem;
import Engine.Resource.Archive;
import std;
#endif

namespace hg::editor::import {
	using Sha256Digest = engine::crypto::Sha256Digest;

	// path: project-relative, generic ('/') form
	struct FileStamp {
		fs::Path path;
		u64 size = 0uLL;
		s64 mtime = 0LL;
		Sha256Digest hash {};

		[[nodiscard]] bool operator==(ref<const FileStamp>) const = default;
	};

	struct PartEntry {
		AssetGuid guid;
		AssetTypeId type;
		bool missing = false;
		/** Unchecked by the user: kept so reimport does not report it as added; no asset is written. */
		bool excluded = false;

		[[nodiscard]] bool operator==(ref<const PartEntry>) const = default;
	};

	enum class RecordState : u8 {
		eNormal,
		eSourceDeleted,
		eSourceMissing
	};

	/**
	 * Keys: `slot:<n>` (material slot), `param:<label>` (instance parameter), `name` (rename), `type` (type change),
	 * `material` (the material for primitives that name none; per mesh default).
	 */
	using Override = Variant<AssetGuid, String, AssetTypeId, Variant<f32, math::vec3, math::vec4>>;

	struct ImportRecord {
		constexpr static u16 version = 1;

		FileStamp source;
		Vector<FileStamp> dependencies;
		String translatorId;
		u32 translatorVersion = 0u;
		ImportSettings settings;
		DenseMap<PartKey, PartEntry> partMap;
		DenseMap<PartKey, DenseMap<String, Override>> overrides;
		RecordState state = RecordState::eNormal;
		s64 importedAt = 0LL;

		/** The version stored in the archive; `writeRecord` writes it back. */
		u16 storedVersion = version;
		/**
		 * Set by `readRecord` when `storedVersion` is newer than `version`: the record loads but must not be saved.
		 * shortcut: read-only flag, map to CommitError eRefused when W03.10 lands
		 */
		bool readOnly = false;

		[[nodiscard]] bool operator==(ref<const ImportRecord>) const = default;
	};

	[[nodiscard]] Result<engine::resource::BufferArchive, engine::diag::Diagnostic> writeRecord(ref<const ImportRecord> record_);

	/** Unknown fields are skipped; a newer `version` loads and sets `readOnly`. */
	[[nodiscard]] Result<ImportRecord, engine::diag::Diagnostic> readRecord(ref<engine::resource::Archive> archive_);
}
