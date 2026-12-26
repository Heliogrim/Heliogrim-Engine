#include "pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "FakeNativeAllocator.hpp"

import Engine.Common;
import Engine.Graphics;
import std;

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

	TEST(SparseBufferBinding, FailedLoadDropsAllNewPages) {
		constexpr auto pageSize = 64uLL * 1024uLL;
		constexpr auto pages = 4uLL;

		const auto native = make_sptr<FakeNativeAllocator>();
		auto alloc = memory::GlobalPooledAllocator { native };
		auto memory = make_uptr<VirtualMemory>(
			&alloc,
			memory::MemoryLayout { .align = pageSize, .props = MemoryProperty::eDeviceLocal, .typeBits = 0x1u },
			pages * pageSize
		);
		auto buffer = SparseBuffer { std::move(memory), pages * pageSize, vk::Buffer {}, vk::BufferUsageFlags {} };
		ASSERT_TRUE(buffer.growPages(1uLL));

		native->_budget = 1;
		EXPECT_FALSE(buffer.growPages(pages));
		EXPECT_EQ(buffer.getPageCount(), 1uLL);
		EXPECT_EQ(buffer.memoryResidentialSize(), pageSize);

		native->_budget = static_cast<s64>(pages);
		ASSERT_TRUE(buffer.growPages(pages));
		EXPECT_EQ(buffer.memoryResidentialSize(), pages * pageSize);

		buffer.updateBindingData(1uLL);
		ASSERT_EQ(buffer.bindings().size(), pages - 1uLL);
		for (auto page = 1uLL; page < pages; ++page) {
			const auto& binding = buffer.bindings()[page - 1uLL];
			EXPECT_EQ(binding.resourceOffset, page * pageSize);
			EXPECT_TRUE(binding.memory);
		}
	}
}
