#include "pch.h"

/**/

namespace hg::test {
	namespace {
		class JoltEnvironment final :
			public ::testing::Environment {
		public:
			void SetUp() override {
				JPH::RegisterDefaultAllocator();
				JPH::Factory::sInstance = new JPH::Factory();
				JPH::RegisterTypes();
			}

			void TearDown() override {
				JPH::UnregisterTypes();
				delete std::exchange(JPH::Factory::sInstance, nullptr);
			}
		};

		// Jolt's hooks are process-wide: install them once, before RUN_ALL_TESTS (gtest owns the environment).
		[[maybe_unused]] const auto joltEnvironment = ::testing::AddGlobalTestEnvironment(new JoltEnvironment {});
	}
}
