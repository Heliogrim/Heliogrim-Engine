#pragma once

#include "gtest/gtest.h"

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::test {
	/* The file is next to the test binary, inside the build tree. */
	[[nodiscard]] inline std::filesystem::path writeTestLog(const StringView name_, const StringView content_) {
		auto path = std::filesystem::path { testing::internal::GetArgvs().front() }.parent_path() / name_;
		auto stream = std::ofstream { path, std::ios::binary | std::ios::trunc };
		stream << content_;
		return path;
	}

	[[nodiscard]] inline String logLine(const StringView level_, const StringView text_) {
		return std::format("[2027-01-02 10:00:00.000] [LogFile] [{}] {}\r\n", level_, text_);
	}
}
