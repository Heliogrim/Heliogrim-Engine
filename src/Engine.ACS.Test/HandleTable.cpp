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

		const auto handle = table.acquire(&value);
		EXPECT_EQ(handle.domain(), domain.id);
		EXPECT_EQ(table.resolve(handle), &value);
	}

	TEST(Handle, StaleAfterReleaseAndReuse) {
		const DomainGuard domain {};
		HandleTable table { domain.id };
		int a = 0, b = 0;

		const auto first = table.acquire(&a);
		table.release(first);
		EXPECT_EQ(table.resolve(first), nullptr);

		const auto second = table.acquire(&b);
		EXPECT_EQ(second.slot(), first.slot());
		EXPECT_NE(second.generation(), first.generation());
		EXPECT_EQ(table.resolve(first), nullptr);
		EXPECT_EQ(table.resolve(second), &b);
	}

	TEST(Handle, GenerationWrapRetiresIndex) {
		// Fixed id outside the low range other tests acquire: the high-water mark of this id ends at the mask.
		HandleTable table { static_cast<DomainId>(4095) };
		int value = 0;

		auto handle = table.acquire(&value);
		const auto index = handle.slot();
		auto last = handle;
		for (u64 cycle = 0uLL; handle.slot() == index && cycle <= Handle::generationMask + 1uLL; ++cycle) {
			last = handle;
			table.release(handle);
			handle = table.acquire(&value);
		}

		EXPECT_NE(handle.slot(), index);
		EXPECT_EQ(last.generation(), Handle::generationMask);
		EXPECT_EQ(table.resolve(last), nullptr);
		EXPECT_EQ(table.resolve(handle), &value);

		// The saturated id is permanently exhausted: draining the registry never hands it out.
		Vector<DomainId> drained {};
		for (auto id = acquireDomain(); id != volatileDomain; id = acquireDomain()) {
			drained.emplace_back(id);
		}
		for (const auto id : drained) {
			releaseDomain(id);
		}
		EXPECT_FALSE(drained.empty());
		EXPECT_EQ(std::ranges::find(drained, static_cast<DomainId>(4095)), drained.end());
	}

	TEST(Handle, BigDomainIdIsMasked) {
		HandleTable table { static_cast<DomainId>(5000) };
		int value = 0;

		const auto handle = table.acquire(&value);
		EXPECT_EQ(table.domain(), static_cast<DomainId>(5000u & Handle::domainMask));
		EXPECT_EQ(handle.domain(), table.domain());
		EXPECT_EQ(table.resolve(handle), &value);
	}

	TEST(Handle, Rebind) {
		const DomainGuard domain {};
		HandleTable table { domain.id };
		int a = 0, b = 0;

		const auto handle = table.acquire(&a);
		table.rebind(handle, &b);
		EXPECT_EQ(table.resolve(handle), &b);
	}

	TEST(Handle, ReleaseAllInvalidatesDomain) {
		const DomainGuard domain {};
		HandleTable table { domain.id };
		int a = 0, b = 0;

		const auto ha = table.acquire(&a);
		const auto hb = table.acquire(&b);
		table.releaseAll();
		EXPECT_EQ(table.resolve(ha), nullptr);
		EXPECT_EQ(table.resolve(hb), nullptr);

		// Reacquire twice so the indices of both old handles are live again.
		const auto hc = table.acquire(&a);
		const auto hd = table.acquire(&b);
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
		Handle stale; {
			HandleTable table { first };
			stale = table.acquire(&a);
		}
		releaseDomain(first);

		const DomainGuard second {};
		ASSERT_EQ(second.id, first);
		HandleTable table { second.id };
		const auto fresh = table.acquire(&b);
		EXPECT_EQ(fresh.slot(), stale.slot());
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
			handles.emplace_back(table.acquire(&value));
		}
		for (size_t i = 0; i < values.size(); ++i) {
			ASSERT_EQ(table.resolve(handles[i]), &values[i]);
		}
	}
}
