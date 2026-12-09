#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
import Engine.Filesystem;
import Engine.Storage.Registry;
#endif

namespace hg::engine::storage {
	class StorageSystem;
}

namespace hg::engine::storage {
	/**
	 * Reads the whole file at an absolute path through the storage system.
	 *
	 * @returns Ok(None), if the file is missing or irregular, or the scheme has no storage (so callers can probe the
	 *  next candidate); Ok(text) otherwise. A failed storage request or query is an error diagnostic.
	 */
	[[nodiscard]] Result<Opt<String>, diag::Diagnostic> readTextViaStorage(
		_In_ ref<StorageSystem> system_,
		_In_ ref<const UrlScheme> scheme_,
		_In_ ref<const fs::Path> absolutePath_
	);
}
