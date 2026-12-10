#include "pch.h"

/**/

import std;
import Engine.Common;
import Engine.Observability;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	namespace {
		[[nodiscard]] Record make(u64 n_) noexcept {
			return Record {
				.time = n_,
				.id = n_ * 3uz + 1uz,
				.payload = n_ ^ 0xA5A5A5A5A5A5A5A5uz,
				.track = static_cast<u32>(n_),
				.kind = RecordKind::eBegin
			};
		}

		[[nodiscard]] bool wellFormed(ref<const Record> r_) noexcept {
			const auto expected = make(r_.time);
			return r_.id == expected.id && r_.payload == expected.payload && r_.track == expected.track &&
				r_.kind == RecordKind::eBegin;
		}
	}

	TEST(Ring, PushDrainOrder) {
		Vector<Record> storage(8uz);
		TraceRing ring { storage };
		for (auto i = 0uz; i < 5uz; ++i) {
			ring.push(make(i));
		}

		Vector<Record> out(16uz);
		u64 dropped = 0;
		const auto n = ring.drain(out, dropped);

		ASSERT_EQ(n, 5uz);
		EXPECT_EQ(dropped, 0uz);
		for (auto i = 0uz; i < n; ++i) {
			EXPECT_EQ(out[i].time, i);
		}
		EXPECT_EQ(ring.drain(out, dropped), 0uz);
	}

	TEST(Ring, OverwriteOldest) {
		Vector<Record> storage(8uz);
		TraceRing ring { storage };
		for (auto i = 0uz; i < 20uz; ++i) {
			ring.push(make(i));
		}

		Vector<Record> out(16uz);
		u64 dropped = 0;
		const auto n = ring.drain(out, dropped);

		ASSERT_EQ(n, 8uz);
		EXPECT_EQ(dropped, 12uz);
		for (auto i = 0uz; i < n; ++i) {
			EXPECT_EQ(out[i].time, 12uz + i);
		}
	}

	TEST(Ring, SmallOutputKeepsRemainder) {
		Vector<Record> storage(8uz);
		TraceRing ring { storage };
		for (auto i = 0uz; i < 6uz; ++i) {
			ring.push(make(i));
		}

		Vector<Record> out(4uz);
		u64 dropped = 0;
		EXPECT_EQ(ring.drain(out, dropped), 4uz);
		EXPECT_EQ(ring.drain(out, dropped), 2uz);
		EXPECT_EQ(out[0].time, 4uz);
		EXPECT_EQ(dropped, 0uz);
	}

	TEST(Ring, ConcurrentNoTornRecords) {
		constexpr auto total = 10'000'000uz;

		Vector<Record> storage(256uz);
		TraceRing ring { storage };
		std::atomic<bool> done { false };

		std::thread producer { [&] {
			for (auto i = 0uz; i < total; ++i) {
				ring.push(make(i));
			}
			done.store(true, std::memory_order::release);
		} };

		Vector<Record> out(256uz);
		u64 dropped = 0;
		u64 drained = 0;
		u64 torn = 0;
		u64 unordered = 0;
		u64 next = 0;

		auto collect = [&] {
			const auto n = ring.drain(out, dropped);
			for (auto i = 0uz; i < n; ++i) {
				torn += wellFormed(out[i]) ? 0uz : 1uz;
				unordered += (out[i].time < next) ? 1uz : 0uz;
				next = out[i].time + 1uz;
			}
			drained += n;
		};

		while (not done.load(std::memory_order::acquire)) {
			collect();
			// A lagging consumer guarantees overruns during the copy.
			std::this_thread::yield();
		}
		producer.join();
		for (auto i = 0uz; i < 8uz; ++i) {
			collect();
		}

		EXPECT_EQ(torn, 0uz);
		EXPECT_EQ(unordered, 0uz);
		EXPECT_GT(dropped, 0uz);
		EXPECT_EQ(drained + dropped, total);
	}
}
