#pragma once

#include "../Translator/TranslatorRegistry.hpp"
#include "ImportRecord.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Filesystem;
import std;
#endif

namespace hg::editor::import {
	enum class Staleness : u8 {
		eCurrent,
		eContentChanged,
		eTranslatorNewer,
		eSourceMissing,
		eSourceLocked
	};

	struct OpenFailure {
		bool locked;
	};

	struct FileProbe {
		/** Size and last-write time; `None` if the file does not exist. */
		FnRef<Opt<std::pair<u64, s64>>(ref<const fs::Path>)> stat;
		FnRef<Result<Sha256Digest, OpenFailure>(ref<const fs::Path>)> hash;
	};

	/**
	 * Cheap stamp check first, hash only when size or mtime moved. A touched file with the same hash refreshes its stamp.
	 * A missing file sets `RecordState::eSourceMissing`; a locked one leaves the state alone.
	 */
	[[nodiscard]] Staleness detect(
		ref<ImportRecord> record_,
		ref<const TranslatorRegistry> registry_,
		ref<const FileProbe> probe_
	);

	/** Production probe, paths are used as given: the caller resolves project-relative paths. */
	[[nodiscard]] Opt<std::pair<u64, s64>> statFile(ref<const fs::Path> path_);

	/** Opens with read access and no write sharing; a sharing violation reports `locked`. */
	[[nodiscard]] Result<Sha256Digest, OpenFailure> hashFile(ref<const fs::Path> path_);
}
