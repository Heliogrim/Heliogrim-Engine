#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace Performance {
	struct Timer {
	public:
		hg::u64 nanos = 0u;
		std::chrono::steady_clock::time_point start;

	public:
		void begin() {
			start = std::chrono::steady_clock::now();
		}

		void end() {
			nanos += static_cast<hg::u64>(
				std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count()
			);
		}

		[[nodiscard]] double per(const hg::u64 records_) const {
			return static_cast<double>(nanos) / static_cast<double>(records_);
		}
	};
}
