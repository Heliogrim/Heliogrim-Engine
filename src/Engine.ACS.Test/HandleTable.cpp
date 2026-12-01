#include "pch.h"

/**/

import Engine.ACS;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace Acs {
	namespace {
		/** Releases the domain on scope exit, also after a failed ASSERT. */
		struct DomainGuard {
			DomainId id = acquireDomain();

			~DomainGuard() {
				releaseDomain(id);
			}
		};
	}

	TEST(Handle, ResolveAfterAcquire) {
		const DomainGuard domain {};
		HandleTable table { domain.id };
		int value = 0;

		const auto handle = table.acquire(&value, nextUid());
		EXPECT_EQ(handle.domain(), domain.id);
		EXPECT_EQ(table.resolve(handle), &value);
	}

	TEST(Handle, KeysAreSixteenBytes) {
		static_assert(sizeof(Handle) == 16uLL);
		static_assert(sizeof(ComponentKey) == 16uLL);
		static_assert(not std::is_convertible_v<u64, Uid>);
	}

	TEST(Handle, UidsRiseAndNeverRepeat) {
		const auto a = nextUid();
		const auto b = nextUid();
		EXPECT_NE(a, invalidUid);
		EXPECT_LT(static_cast<u64>(a), static_cast<u64>(b));
	}

	TEST(Handle, ReusedSlotNeverMatchesOldKey) {
		const DomainGuard domain {};
		HandleTable table { domain.id };
		int a = 0, b = 0;

		const auto first = table.acquire(&a, nextUid());
		table.release(first);
		EXPECT_EQ(table.resolve(first), nullptr);

		const auto second = table.acquire(&b, nextUid());
		EXPECT_EQ(second.slot(), first.slot());
		EXPECT_NE(second.uid(), first.uid());
		EXPECT_EQ(table.resolve(first), nullptr);
		EXPECT_EQ(table.resolve(second), &b);
	}

	TEST(Handle, LocationSplit) {
		const auto at = Location::make(DomainId { 4095u }, SlotIndex { Location::slotMask - 1u });
		EXPECT_EQ(at.domain(), DomainId { 4095u });
		EXPECT_EQ(at.slot(), SlotIndex { Location::slotMask - 1u });
		EXPECT_EQ(at.bits, (4095u << 20u) | (Location::slotMask - 1u));
	}

	TEST(HandleDeathTest, FullDomainAsserts) {
		HandleTable table { DomainId { 4094u } };
		int value = 0;
		for (u32 i = 0u; i < Location::slotMask; ++i) {
			ASSERT_NE(table.acquire(&value, nextUid()), Handle {});
		}
#if defined(NDEBUG)
		EXPECT_EQ(table.acquire(&value, nextUid()), Handle {});
#else
		EXPECT_DEATH(std::ignore = table.acquire(&value, nextUid()), "");
#endif
	}

	TEST(Handle, BigDomainIdIsMasked) {
		HandleTable table { static_cast<DomainId>(5000) };
		int value = 0;

		const auto handle = table.acquire(&value, nextUid());
		EXPECT_EQ(table.domain(), static_cast<DomainId>(5000u & Location::domainMask));
		EXPECT_EQ(handle.domain(), table.domain());
		EXPECT_EQ(table.resolve(handle), &value);
	}

	TEST(Handle, Rebind) {
		const DomainGuard domain {};
		HandleTable table { domain.id };
		int a = 0, b = 0;

		const auto handle = table.acquire(&a, nextUid());
		table.rebind(handle, &b);
		EXPECT_EQ(table.resolve(handle), &b);
	}

	TEST(Handle, ReleaseAllInvalidatesDomain) {
		const DomainGuard domain {};
		HandleTable table { domain.id };
		int a = 0, b = 0;

		const auto ha = table.acquire(&a, nextUid());
		const auto hb = table.acquire(&b, nextUid());
		table.releaseAll();
		EXPECT_EQ(table.resolve(ha), nullptr);
		EXPECT_EQ(table.resolve(hb), nullptr);

		// Reacquire twice so the indices of both old handles are live again.
		const auto hc = table.acquire(&a, nextUid());
		const auto hd = table.acquire(&b, nextUid());
		EXPECT_TRUE(hc.slot() == ha.slot() || hc.slot() == hb.slot());
		EXPECT_TRUE(hd.slot() == ha.slot() || hd.slot() == hb.slot());
		EXPECT_EQ(table.resolve(ha), nullptr);
		EXPECT_EQ(table.resolve(hb), nullptr);
		EXPECT_EQ(table.resolve(hc), &a);
		EXPECT_EQ(table.resolve(hd), &b);
	}

	TEST(Handle, StaleAfterDomainIdReuse) {
		int a = 0, b = 0;

		const auto first = acquireDomain();
		Handle stale {}; {
			HandleTable table { first };
			stale = table.acquire(&a, nextUid());
		}
		releaseDomain(first);

		const DomainGuard second {};
		ASSERT_EQ(second.id, first);
		HandleTable table { second.id };
		const auto fresh = table.acquire(&b, nextUid());
		EXPECT_EQ(fresh.slot(), stale.slot());
		EXPECT_NE(fresh.uid(), stale.uid());
		EXPECT_EQ(table.resolve(stale), nullptr);
		EXPECT_EQ(table.resolve(fresh), &b);
	}

	TEST(Handle, PagedGrowth) {
		const DomainGuard domain {};
		HandleTable table { domain.id };
		Vector<int> values(100000);
		Vector<Handle> handles;
		handles.reserve(values.size());

		for (auto& value : values) {
			handles.emplace_back(table.acquire(&value, nextUid()));
		}
		for (size_t i = 0; i < values.size(); ++i) {
			ASSERT_EQ(table.resolve(handles[i]), &values[i]);
		}
	}
}
