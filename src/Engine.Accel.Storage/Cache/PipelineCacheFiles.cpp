#include "PipelineCacheFiles.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <ShlObj.h>
#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Ole32.lib")
#endif

#include <Engine.Common/String/Utf8String.hpp>

import Engine.Accel.Compile;
import Engine.Filesystem;
import Engine.Logging;
import std;

using namespace hg::engine;
using namespace hg;

namespace {
	constexpr auto artifactFile = "accel-artifacts.bin";

	[[nodiscard]] Opt<std::filesystem::path> fileOf(const StringView name_);
	[[nodiscard]] bool readAll(ref<const std::filesystem::path> path_, const u64 cap_, ref<Vector<u8>> out_) noexcept;
	[[nodiscard]] bool writeAtomic(ref<const std::filesystem::path> path_, const std::span<const u8> bytes_) noexcept;
}

std::filesystem::path accel::defaultPipelineCacheDir() {
#ifdef _WIN32
	auto raw = PWSTR { nullptr };
	if (SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &raw) != S_OK) {
		CoTaskMemFree(raw);
		return {};
	}

	auto dir = std::filesystem::path { raw };
	CoTaskMemFree(raw);
	return dir / "Heliogrim" / "Cache" / "Pipelines";
#else
	// shortcut: no per-user cache directory off Windows, so no persistence; add XDG_CACHE_HOME or ~/Library/Caches when those platforms ship
	return {};
#endif
}

accel::PipelineCacheFiles::PipelineCacheFiles(std::filesystem::path dir_, const u64 artifactCap_, const u64 blobCap_) :
	_dir(std::move(dir_)),
	_artifactCap(artifactCap_),
	_blobCap(blobCap_) {}

void accel::PipelineCacheFiles::load(ref<ArtifactStore> artifacts_, ref<Vector<u8>> driverBlob_, const StringView driverFile_) noexcept {
	if (_dir.empty()) {
		return;
	}

	try {
		auto bytes = Vector<u8> {};
		if (readAll(_dir / artifactFile, _artifactCap, bytes)) {
			artifacts_ = ArtifactStore::load(bytes, currentFingerprint());
		}

		auto blob = Vector<u8> {};
		const auto driverName = fileOf(driverFile_);
		if (not driverName.has_value()) {
			Logger::warn("The driver cache file name is not valid UTF-8; the driver blob is skipped.");

		} else if (not driverFile_.empty() && readAll(_dir / *driverName, _blobCap, blob)) {
			_loadedBlob = blob;
			driverBlob_ = std::move(blob);
		}
	} catch (...) {
		try {
			Logger::warn("Failed to load the pipeline cache; starting cold.");
		} catch (...) {}
	}
}

void accel::PipelineCacheFiles::save(ref<ArtifactStore> artifacts_, const std::span<const u8> driverBlob_, const StringView driverFile_) noexcept {
	if (_dir.empty()) {
		return;
	}

	try {
		auto artifacts = artifacts_.serializeIfDirty();
		const auto blobChanged = not driverFile_.empty() && not driverBlob_.empty() && not std::ranges::equal(driverBlob_, _loadedBlob);
		if (not artifacts.has_value() && not blobChanged) {
			return;
		}

		auto ec = std::error_code {};
		std::filesystem::create_directories(_dir, ec);
		if (ec) {
			Logger::warn(
				"Cannot create the pipeline cache directory '{}': {}",
				engine::fs::Path { _dir }.toUtf8Bytes().value_or("<path is not valid UTF-8>"),
				ec.message()
			);
			return;
		}

		if (artifacts.has_value() && not writeAtomic(_dir / artifactFile, *artifacts)) {
			Logger::warn(
				"Failed to write '{}'; the previous file is kept.",
				engine::fs::Path { _dir / artifactFile }.toUtf8Bytes().value_or("<path is not valid UTF-8>")
			);
		}

		if (blobChanged) {
			const auto driverName = fileOf(driverFile_);
			if (not driverName.has_value()) {
				Logger::warn("The driver cache file name is not valid UTF-8; the driver blob is not written.");
				return;
			}

			const auto path = _dir / *driverName;
			if (writeAtomic(path, driverBlob_)) {
				_loadedBlob.assign(driverBlob_.begin(), driverBlob_.end());

			} else {
				Logger::warn(
					"Failed to write '{}'; the previous file is kept.",
					engine::fs::Path { path }.toUtf8Bytes().value_or("<path is not valid UTF-8>")
				);
			}
		}
	} catch (...) {
		try {
			Logger::warn("Failed to save the pipeline cache.");
		} catch (...) {}
	}
}

/**/

namespace {
	[[nodiscard]] Opt<std::filesystem::path> fileOf(const StringView name_) {
		const auto text = fromByteString(name_);
		return text.has_value() ? pathFromUtf8(*text) : None;
	}

	[[nodiscard]] bool readAll(ref<const std::filesystem::path> path_, const u64 cap_, ref<Vector<u8>> out_) noexcept {
		try {
			auto ec = std::error_code {};
			const auto fileSize = std::filesystem::file_size(path_, ec);
			if (ec) {
				return false;
			}

			if (fileSize > cap_) {
				Logger::warn(
					"Ignoring the oversized pipeline cache file '{}'.",
					engine::fs::Path { path_ }.toUtf8Bytes().value_or("<path is not valid UTF-8>")
				);
				return false;
			}

			auto in = std::ifstream { path_, std::ios::binary };
			if (not in) {
				return false;
			}

			out_.resize(static_cast<size_t>(fileSize));
			in.read(reinterpret_cast<ptr<char>>(out_.data()), static_cast<std::streamsize>(fileSize));
			if (not in) {
				out_.clear();
				return false;
			}

			return true;
		} catch (...) {
			out_.clear();
			return false;
		}
	}

	/** `<name>.tmp` then rename over the target; the old file survives any failure. */
	[[nodiscard]] bool writeAtomic(ref<const std::filesystem::path> path_, const std::span<const u8> bytes_) noexcept {
		try {
			auto tmp = path_;
#ifdef _WIN32
			// per-process name, so concurrent writers never share a temp file
			// shortcut: no fsync before rename and stale <name>.<pid>.tmp files are never swept, add both when torn caches are seen (load already rejects torn files)
			tmp += "." + std::to_string(::GetCurrentProcessId()) + ".tmp";
#else
			tmp += ".tmp";
#endif
			{
				auto out = std::ofstream { tmp, std::ios::binary | std::ios::trunc };
				out.write(reinterpret_cast<ptr<const char>>(bytes_.data()), static_cast<std::streamsize>(bytes_.size()));
				out.flush();
				out.close();
				if (not out) {
					auto removeEc = std::error_code {};
					std::filesystem::remove(tmp, removeEc);
					return false;
				}
			}

			auto ec = std::error_code {};
			std::filesystem::rename(tmp, path_, ec);
			if (ec) {
				std::filesystem::remove(tmp, ec);
				return false;
			}

			return true;
		} catch (...) {
			return false;
		}
	}
}
