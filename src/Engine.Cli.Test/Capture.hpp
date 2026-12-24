#pragma once

#include <cstdio>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::test {
	/* a stream over a temporary file, read back as a whole */
	struct Capture {
		Capture() {
			if (handle == nullptr) {
				::hg::panic("Could not create a temporary file.");
			}
		}

		Capture(const Capture&) = delete;

		~Capture() {
			std::fclose(handle);
		}

	public:
		ptr<std::FILE> handle = std::tmpfile();

	public:
		[[nodiscard]] String text() const {
			std::fflush(handle);
			std::rewind(handle);

			auto result = String {};
			for (auto c = std::fgetc(handle); c != EOF; c = std::fgetc(handle)) {
				result.push_back(static_cast<char>(c));
			}
			return result;
		}
	};

	/* a stream every write fails on */
	struct ReadOnly {
		ReadOnly() {
#ifdef _WIN32
			handle = std::fopen("NUL", "rb");
#else
			handle = std::fopen("/dev/null", "rb");
#endif
			if (handle == nullptr) {
				::hg::panic("Could not open the null device.");
			}
		}

		ReadOnly(const ReadOnly&) = delete;

		~ReadOnly() {
			std::fclose(handle);
		}

	public:
		ptr<std::FILE> handle = nullptr;
	};
}
