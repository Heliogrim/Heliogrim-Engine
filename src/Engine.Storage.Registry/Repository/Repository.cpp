#include "Repository.inl.hpp"

import Engine.Common;
import Engine.Filesystem;
import Engine.Logging;

using namespace hg;

Opt<String> engine::storage::system::storageKey(ref<const hg::fs::Path> path_) {
	auto text = path_.toUtf8Bytes();
	if (not text.has_value()) {
		IM_CORE_WARN("Skipping a storage url with a path that is not valid UTF-8.");
	}

	return text;
}
