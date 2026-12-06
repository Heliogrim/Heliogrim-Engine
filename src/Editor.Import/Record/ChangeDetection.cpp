#include "ChangeDetection.hpp"

#include <Engine.Common/stdafx.h>

import Engine.Common;
import Engine.Crypto;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	enum class Step : u8 { eSame, eChanged, eMissing, eLocked };

	Step check(ref<FileStamp> stamp_, ref<const FileProbe> probe_, ref<bool> missing_);
}

Staleness hg::editor::import::detect(
	ref<ImportRecord> record_,
	ref<const TranslatorRegistry> registry_,
	ref<const FileProbe> probe_
) {
	const auto classify = [&](ref<FileStamp> stamp_, ref<Staleness> out_) {
		auto missing = false;
		switch (check(stamp_, probe_, missing)) {
			case Step::eSame: return false;
			case Step::eChanged: out_ = Staleness::eContentChanged; return true;
			case Step::eLocked: out_ = Staleness::eSourceLocked; return true;
			default: break;
		}
		if (missing) {
			record_.state = RecordState::eSourceMissing;
		}
		out_ = Staleness::eSourceMissing;
		return true;
	};

	auto result = Staleness::eCurrent;
	if (classify(record_.source, result)) {
		return result;
	}

	for (auto& dep : record_.dependencies) {
		if (classify(dep, result)) {
			return result;
		}
	}

	const auto translator = registry_.byId(record_.translatorId);
	// shortcut: removed translator reads as current; the reimport UI reports the missing translator
	if (translator != nullptr && translator->info().version > record_.translatorVersion) {
		return Staleness::eTranslatorNewer;
	}

	return Staleness::eCurrent;
}

Opt<std::pair<u64, s64>> hg::editor::import::statFile(ref<const fs::Path> path_) {
	auto ec = std::error_code {};
	const auto native = std::filesystem::path { path_.native() };
	// file_clock epoch is platform-specific: a record carried to another platform takes the hash path
	const auto size = std::filesystem::file_size(native, ec);
	if (ec) {
		return None;
	}

	const auto time = std::filesystem::last_write_time(native, ec);
	if (ec) {
		return None;
	}

	return SomeVal<std::pair<u64, s64>>(static_cast<u64>(size), static_cast<s64>(time.time_since_epoch().count()));
}

Result<Sha256Digest, OpenFailure> hg::editor::import::hashFile(ref<const fs::Path> path_) {
	auto hasher = engine::crypto::Sha256 {};
	auto buffer = std::array<u8, 65536uLL> {};
	const auto feed = [&](const u64 n_) {
		hasher.update(std::span<const _::byte> { reinterpret_cast<ptr<const _::byte>>(buffer.data()), static_cast<size_t>(n_) });
	};

#if ENV_WIN
	const auto handle = ::CreateFileW(
		path_.native().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr
	);
	if (handle == INVALID_HANDLE_VALUE) {
		const auto err = ::GetLastError();
		return Unexpected<OpenFailure> { OpenFailure { err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION } };
	}

	for (;;) {
		auto read = DWORD { 0 };
		if (not ::ReadFile(handle, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
			::CloseHandle(handle);
			return Unexpected<OpenFailure> { OpenFailure { false } };
		}

		if (read == 0) { break; }
		feed(read);
	}
	::CloseHandle(handle);
#else
	// shortcut: no sharing-violation detection off Windows, add flock probing when a POSIX target ships
	auto in = std::ifstream { std::filesystem::path { path_.native() }, std::ios::binary };
	if (not in) {
		return Unexpected<OpenFailure> { OpenFailure { false } };
	}

	while (in.read(reinterpret_cast<ptr<char>>(buffer.data()), static_cast<std::streamsize>(buffer.size())) || in.gcount() > 0) {
		feed(static_cast<u64>(in.gcount()));
	}
	if (in.bad()) {
		return Unexpected<OpenFailure> { OpenFailure { false } };
	}
#endif
	return std::move(hasher).finalize();
}

/**/

namespace {
	/** Outcome of comparing one stamp against the probe; a touched file with the same hash counts as `eSame`. */

	Step check(ref<FileStamp> stamp_, ref<const FileProbe> probe_, ref<bool> missing_) {
		const auto st = probe_.stat(stamp_.path);
		if (not st.has_value()) {
			missing_ = true;
			return Step::eMissing;
		}

		if (st->first == stamp_.size && st->second == stamp_.mtime) {
			return Step::eSame;
		}

		const auto digest = probe_.hash(stamp_.path);
		if (not digest.has_value()) {
			return digest.error().locked ? Step::eLocked : Step::eMissing;
		}

		if (digest.value() != stamp_.hash) {
			return Step::eChanged;
		}

		stamp_.size = st->first;
		stamp_.mtime = st->second;
		return Step::eSame;
	}
}
