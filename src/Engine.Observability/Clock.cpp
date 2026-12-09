module;

#if defined(_WIN32)
#include <intrin.h>
#include <Windows.h>
#endif

module Engine.Observability;

import std;
import Engine.Common;

import :Clock;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::engine::obs {
	namespace {
		constexpr auto calibrationTime = std::chrono::milliseconds { 50 };

		[[nodiscard]] u64 qpcFrequency() noexcept;
	}
}

u64 hg::engine::obs::queryQpc() noexcept {
	#if defined(_WIN32)
	LARGE_INTEGER value {};
	::QueryPerformanceCounter(&value);
	return static_cast<u64>(value.QuadPart);
	#else
	return static_cast<u64>(std::chrono::steady_clock::now().time_since_epoch().count());
	#endif
}

bool hg::engine::obs::hasInvariantTsc() noexcept {
	#if defined(_WIN32) && (defined(_M_X64) || defined(_M_IX86))
	int regs[4] {};
	__cpuid(regs, static_cast<int>(0x80000000u));
	if (static_cast<u32>(regs[0]) < 0x80000007u) {
		return false;
	}

	__cpuid(regs, static_cast<int>(0x80000007u));
	return (static_cast<u32>(regs[3]) & (1u << 8u)) != 0u;
	#else
	return false;
	#endif
}

ClockInfo hg::engine::obs::calibrate([[maybe_unused]] const bool invariantTsc_) {
	ClockInfo info {};
	const auto qpcHz = qpcFrequency();

	#if defined(_WIN32) && (defined(_M_X64) || defined(_M_IX86))
	if (invariantTsc_) {
		qpcActive.store(false, std::memory_order_relaxed);

		const auto q0 = queryQpc();
		const auto t0 = now();
		std::this_thread::sleep_for(calibrationTime);
		const auto q1 = queryQpc();
		const auto t1 = now();

		info.kind = ClockKind::eTsc;
		info.ticksPerSecond = static_cast<u64>(std::llround(static_cast<double>(t1 - t0) * static_cast<double>(qpcHz) / static_cast<double>(q1 - q0)));
	} else
	#endif
	{
		qpcActive.store(true, std::memory_order_relaxed);
		info.kind = ClockKind::eQpc;
		info.ticksPerSecond = qpcHz;
	}

	info.startUtcNs = static_cast<u64>(
		std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count()
	);
	info.startTicks = now();
	return info;
}

/**/

namespace hg::engine::obs {
	namespace {
		[[nodiscard]] u64 qpcFrequency() noexcept {
		#if defined(_WIN32)
			LARGE_INTEGER freq {};
			::QueryPerformanceFrequency(&freq);
			return static_cast<u64>(freq.QuadPart);
		#else
			return static_cast<u64>(std::chrono::steady_clock::period::den / std::chrono::steady_clock::period::num);
		#endif
		}
	}
}
