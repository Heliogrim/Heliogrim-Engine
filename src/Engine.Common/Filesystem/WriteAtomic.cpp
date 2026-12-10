#include "WriteAtomic.hpp"

#include "../stdafx.h"

import std;

using namespace hg;

bool hg::writeAtomic(ref<const std::filesystem::path> path_, const std::span<const u8> bytes_) noexcept {
	try {
		auto tmp = path_;
#ifdef _WIN32
		// per-process name, so concurrent writers never share a temp file
		// shortcut: no fsync before rename and stale <name>.<pid>.tmp files are never swept, add both when torn files are seen (readers must reject torn files)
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
