#include "pch.h"

/**/

#include <Engine.Common/Concurrent/ExecutionContext.hpp>

import Engine.Common;
import std;

using namespace hg;

namespace hg::test {
	namespace {
		inline constexpr u64 hookedId = 0x42uLL;
		inline std::atomic_uint relaxCalls { 0u };

		u64 hookedContextId() noexcept {
			return hookedId;
		}

		void hookedRelax() {
			relaxCalls.fetch_add(1u);
		}

		inline constexpr concurrent::ExecutionContextHooks noHooks {};
		inline constexpr concurrent::ExecutionContextHooks fullHooks { .id = &hookedContextId, .relax = &hookedRelax };
		inline constexpr concurrent::ExecutionContextHooks idOnlyHooks { .id = &hookedContextId };

		/** Restores the no-hook state, so other tests of this executable see the thread fallback */
		class HooksReset {
		public:
			HooksReset() { concurrent::installExecutionContextHooks(noHooks); }

			~HooksReset() { concurrent::installExecutionContextHooks(noHooks); }
		};
	}

	TEST(ExecutionContext, ThreadFallbackIdIsStableNonZeroAndDistinctPerThread) {
		const HooksReset reset {};

		const auto here = concurrent::executionContextId();
		EXPECT_NE(here, 0uLL);
		EXPECT_EQ(here, concurrent::executionContextId());
		EXPECT_EQ(here, concurrent::threadExecutionContextId());

		u64 there = 0uLL;
		std::thread { [&] { there = concurrent::executionContextId(); } }.join();
		EXPECT_NE(there, 0uLL);
		EXPECT_NE(there, here);
	}

	TEST(ExecutionContext, InstalledHooksAreUsed) {
		const HooksReset reset {};
		relaxCalls.store(0u);

		concurrent::installExecutionContextHooks(fullHooks);

		EXPECT_EQ(concurrent::executionContextId(), hookedId);
		EXPECT_NE(concurrent::threadExecutionContextId(), hookedId);

		concurrent::relax();
		EXPECT_EQ(relaxCalls.load(), 1u);
	}

	TEST(ExecutionContext, NullHookMemberFallsBackIndividually) {
		const HooksReset reset {};
		relaxCalls.store(0u);

		concurrent::installExecutionContextHooks(idOnlyHooks);

		EXPECT_EQ(concurrent::executionContextId(), hookedId);
		EXPECT_NO_THROW(concurrent::relax());
		EXPECT_EQ(relaxCalls.load(), 0u);
	}

	TEST(ExecutionContext, ResetRestoresThreadFallback) {
		concurrent::installExecutionContextHooks(fullHooks);
		concurrent::installExecutionContextHooks(noHooks);

		EXPECT_EQ(concurrent::executionContextId(), concurrent::threadExecutionContextId());
	}
}
