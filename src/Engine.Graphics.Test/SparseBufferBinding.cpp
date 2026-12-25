#include "pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import Engine.Graphics;

using namespace hg;
using namespace hg::engine::graphics;

namespace hg::test {
	// No device: the pages are never loaded, so their binds carry no memory.
	TEST(SparseBufferBinding, GrowthBindsOnlyNewPages) {
		constexpr auto pageSize = 64uLL * 1024uLL;
		constexpr auto pages = 8uLL;

		auto memory = make_uptr<VirtualMemory>(
			nullptr,
			memory::MemoryLayout { .align = pageSize, .props = MemoryProperty::eDeviceLocal, .typeBits = ~0u },
			pages * pageSize
		);
		auto buffer = SparseBuffer { std::move(memory), pages * pageSize, vk::Buffer {}, vk::BufferUsageFlags {} };

		for (auto page = 0uLL; page < pages; ++page) {
			buffer.addPage(pageSize, page * pageSize);
			buffer.updateBindingData(page);

			ASSERT_EQ(buffer.bindings().size(), 1uLL);
			EXPECT_EQ(buffer.bindings()[0].resourceOffset, page * pageSize);
		}

		buffer.updateBindingData(pages);
		EXPECT_TRUE(buffer.bindings().empty());

		// Without an index every page is bound, once.
		buffer.updateBindingData();
		ASSERT_EQ(buffer.bindings().size(), pages);
		for (auto page = 0uLL; page < pages; ++page) {
			EXPECT_EQ(buffer.bindings()[page].resourceOffset, page * pageSize);
		}
	}
}
