#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/** A hitch is a frame over 1.5x the running p50 that overlapped an in-flight driver create. */
	[[nodiscard]] constexpr bool isHitch(const u64 frameMicros_, const u64 p50_, const bool inflight_) noexcept {
		return inflight_ && p50_ > 0uLL && frameMicros_ * 2uLL > p50_ * 3uLL;
	}

	static_assert(isHitch(1501uLL, 1000uLL, true));
	static_assert(not isHitch(1500uLL, 1000uLL, true));
	static_assert(not isHitch(9000uLL, 1000uLL, false));
	static_assert(not isHitch(9000uLL, 0uLL, true));

	/** Fixed ring of the last 120 frame times of one render target. */
	class FrameTimes {
	private:
		std::array<u64, 120uz> _ring {};
		size_t _total = 0uz;

	public:
		void push(const u64 micros_) noexcept {
			_ring[_total++ % _ring.size()] = micros_;
		}

		/** Median of the stored samples (0 while empty); copies the ring, so call it once per frame. */
		[[nodiscard]] u64 p50() const {
			const auto count = size();
			if (count == 0uz) {
				return 0uLL;
			}

			auto copy = _ring;
			const auto mid = copy.begin() + static_cast<std::ptrdiff_t>(count / 2uz);
			std::nth_element(copy.begin(), mid, copy.begin() + static_cast<std::ptrdiff_t>(count));
			return *mid;
		}

		/** Stored samples, at most the ring size. */
		[[nodiscard]] size_t size() const noexcept {
			return std::min(_total, _ring.size());
		}
	};
}
