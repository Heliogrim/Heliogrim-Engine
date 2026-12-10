#include "pch.h"

/**/

import Engine.Common;

using namespace hg;

namespace Common {
	namespace {
		struct CountingSource {
			u64 calls = 0;
		};

		template <class Type_>
		struct TestAlloc {
			using value_type = Type_;
			using propagate_on_container_move_assignment = std::true_type;
			using is_always_equal = std::false_type;

			ptr<CountingSource> source;

			TestAlloc() = delete;

			explicit TestAlloc(const ptr<CountingSource> source_) noexcept :
				source(source_) {}

			template <class Other_>
			TestAlloc(const TestAlloc<Other_>& other_) noexcept :
				source(other_.source) {}

			[[nodiscard]] Type_* allocate(const std::size_t count_) {
				++source->calls;
				return std::allocator<Type_> {}.allocate(count_);
			}

			void deallocate(Type_* const ptr_, const std::size_t count_) noexcept {
				std::allocator<Type_> {}.deallocate(ptr_, count_);
			}

			template <class Other_>
			[[nodiscard]] bool operator==(const TestAlloc<Other_>& other_) const noexcept {
				return source == other_.source;
			}
		};

		using Pair = std::pair<u32, u32>;
		using Map = DenseMap<u32, u32, std::hash<u32>, std::equal_to<>, TestAlloc<Pair>>;
	}

	TEST(DenseMapAlloc, NonDefaultConstructibleAllocatorCompiles) {
		auto source = CountingSource {};
		auto map = Map { TestAlloc<Pair> { &source } };

		for (auto key = 0u; key < 100u; ++key) {
			map.emplace(key, key);
		}
		EXPECT_GT(source.calls, 0u);
		EXPECT_EQ(map.size(), 100u);

		const auto calls = source.calls;
		map.clear();
		for (auto key = 0u; key < 100u; ++key) {
			map.emplace(key, key);
		}
		EXPECT_EQ(source.calls, calls);
	}

	TEST(DenseMapAlloc, MoveKeepsSource) {
		auto source = CountingSource {};
		auto original = Map { TestAlloc<Pair> { &source } };
		original.emplace(1u, 2u);

		auto moved = Map { std::move(original) };
		EXPECT_EQ(moved.get_allocator(), TestAlloc<Pair> { &source });
		EXPECT_EQ(moved.size(), 1u);
	}
}
