#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Filesystem;
import std;
#endif

namespace hg::editor::import {
	/**
	 * The main file plus every file it pulls in; paths are project-relative.
	 * The service fills `bytes`, translators read only from it. Translators report further files through
	 * `ScenePreview::dependencies` and `NeutralScene::dependencies`, the service loads them into `bytes` and retries.
	 */
	struct SourceSet {
		fs::Path root;
		fs::Path main;
		Vector<fs::Path> dependencies;
		DenseMap<fs::Path, Vector<_::byte>> bytes;
	};
}
