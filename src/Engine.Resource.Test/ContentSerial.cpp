#include "pch.h"

/**/

import Engine.Common;
import Engine.Resource;

using namespace hg;
using namespace hg::engine::resource;

namespace ResourceModule {
	namespace {
		int readInt(engine::resource::Resource<int>& res_) {
			auto guard = res_.acquire(ResourceUsageFlag::eRead);
			return *static_cast<ptr<const int>>(guard.imm().get());
		}
	}

	TEST(ContentSerial, LoadDrawsUniqueSerial) {
		auto a = UniqueResource<int> { 5 };
		auto b = UniqueResource<int> { 5 };

		EXPECT_NE(a.serial(), 0uLL);
		EXPECT_NE(b.serial(), a.serial());
	}

	TEST(ContentSerial, NextIsMonotonicFromOne) {
		const auto first = nextContentSerial();
		const auto second = nextContentSerial();

		EXPECT_GE(first, 1uLL);
		EXPECT_GT(second, first);
	}

	TEST(ContentSerial, UnloadedIsZero) {
		auto res = UniqueResource<int> {};
		EXPECT_EQ(res.serial(), 0uLL);
	}

	TEST(ContentSerial, PointerCtorDrawsSerial) {
		auto loaded = UniqueResource<int> { new int { 3 } };
		auto empty = UniqueResource<int> { static_cast<ptr<int>>(nullptr) };

		EXPECT_NE(loaded.serial(), 0uLL);
		EXPECT_EQ(empty.serial(), 0uLL);
	}

	TEST(ContentSerial, SwapBumpsSerialAndReturnsOld) {
		auto res = UniqueResource<int> { 5 };
		const auto s0 = res.serial();

		auto old = res.swap(7);

		EXPECT_EQ(old, 5);
		EXPECT_EQ(readInt(res), 7);
		EXPECT_GT(res.serial(), s0);
	}

	TEST(ContentSerial, SwapKeepsHolders) {
		auto res = make_smr<UniqueResource<int>>(5);
		auto held = res;

		auto old = res->swap(7);

		EXPECT_EQ(old, 5);
		EXPECT_EQ(readInt(*held), 7);
	}
}
