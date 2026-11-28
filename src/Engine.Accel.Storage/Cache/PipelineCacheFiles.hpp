#pragma once

#include "ArtifactStore.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::accel {
	/** `%LOCALAPPDATA%\Heliogrim\Cache\Pipelines`; empty (persistence off) where no per-user cache directory is known. */
	[[nodiscard]] std::filesystem::path defaultPipelineCacheDir();

	/**
	 * @details Reads and writes the T1a artifact file and the driver blob file of one directory. Synchronous and
	 *  never throwing; the caller picks the thread. A missing file or directory loads as empty, an empty directory path
	 *  switches persistence off. Files are replaced through `<name>.tmp` plus rename, and only when their content changed.
	 */
	// shortcut: std streams instead of io::IoSystem (not reachable from the renderer bundle); route through IoSystem when the cache moves under a module that owns it
	class PipelineCacheFiles {
	public:
		constexpr static u64 artifactCapBytes = 256uLL * 1024uLL * 1024uLL;
		constexpr static u64 blobCapBytes = 64uLL * 1024uLL * 1024uLL;

	public:
		/** Files above the caps load as missing. */
		explicit PipelineCacheFiles(std::filesystem::path dir_, const u64 artifactCap_ = artifactCapBytes, const u64 blobCap_ = blobCapBytes);

	private:
		std::filesystem::path _dir;
		u64 _artifactCap;
		u64 _blobCap;

		/** What `load` read; a blob equal to it is not written again. */
		Vector<u8> _loadedBlob;

	public:
		/** Fills `artifacts_` (fingerprint mismatch or damage yields fewer entries) and `driverBlob_` (raw bytes, validated by the backend). An empty `driverFile_` skips the blob only. */
		void load(ref<ArtifactStore> artifacts_, ref<Vector<u8>> driverBlob_, const StringView driverFile_) noexcept;

		/** Writes the artifacts when dirty and the blob when it differs from what `load` returned; a failed write logs and keeps the old file. */
		void save(ref<ArtifactStore> artifacts_, const std::span<const u8> driverBlob_, const StringView driverFile_) noexcept;
	};
}
