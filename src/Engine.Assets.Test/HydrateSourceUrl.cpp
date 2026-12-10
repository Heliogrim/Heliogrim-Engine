#include "pch.h"

/**/

#include <Engine.Assets.Type/AssetLoad.hpp>
#include <cstring>

import Engine.Assets.Type;
import Engine.Common;
import Engine.Filesystem;
import Engine.Resource.Archive;
import Engine.Serialization;

using namespace hg;
using namespace hg::engine::assets;
using namespace hg::engine::resource;
using namespace hg::engine::serialization;

namespace hg::test {
	/* An empty struct record, owning its bytes for the lifetime of the archive. */
	struct Fixture {
		Fixture() :
			bytes(9),
			view(bytes),
			archive(view),
			ctx(9) {
			const u8 raw[9] { 0xB0, 0, 0, 0, 0, 0, 0, 0, 0 };
			std::memcpy(bytes.data(), raw, sizeof(raw));
		}

		Vector<_::byte> bytes;
		std::span<_::byte> view;
		MemoryReadonlyArchive archive;
		LoadContext ctx;

		[[nodiscard]] StructScopedSlot root() {
			return RootScopedSlot { archive, ScopedSlotStateFlag::eClean, &ctx }.asStruct();
		}
	};

	TEST(HydrateSourceUrl, ShortEntryWarnsAndDrops) {
		Fixture fx {};
		for (const auto entry : { "file:/"sv, "file://"sv, ""sv }) {
			EXPECT_FALSE(hydrateSourceUrl(fx.root(), entry).has_value());
		}
		EXPECT_EQ(fx.ctx.warningCount(), 3uLL);
	}

	TEST(HydrateSourceUrl, WrongPrefixWarnsAndDrops) {
		Fixture fx {};
		EXPECT_FALSE(hydrateSourceUrl(fx.root(), "http://example/a.png"sv).has_value());
		EXPECT_FALSE(hydrateSourceUrl(fx.root(), "C:/res/a.png"sv).has_value());
		EXPECT_EQ(fx.ctx.warningCount(), 2uLL);
	}

	TEST(HydrateSourceUrl, ValidEntryIsKept) {
		Fixture fx {};
		const auto url = hydrateSourceUrl(fx.root(), "file://res/a.png"sv);
		ASSERT_TRUE(url.has_value());
		EXPECT_EQ(fx.ctx.warningCount(), 0uLL);
	}
}
