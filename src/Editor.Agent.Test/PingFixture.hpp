#pragma once

#include <gtest/gtest.h>

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Logging;
import std;
#endif

namespace hg::test {
	/* the ping command and the callbacks that the pipe tests share */
	struct PingFixture final {
		struct PingArgs {
			u32 count = 1;
		};

		class LogEnvironment final :
			public ::testing::Environment {
			void SetUp() override {
				::hg::Logger::setup();
			}

			void TearDown() override {
				::hg::Logger::destroy();
			}
		};

		constexpr static auto pingCommand = engine::cli::command<PingArgs>(
			"ping",
			"Answers.",
			engine::cli::option<&PingArgs::count>("count", "Rows.", engine::cli::range(1, 9))
		);

		inline static std::atomic<int> calls = 0;

		static Result<engine::cli::Outcome, engine::diag::Diagnostic> runPing(
			ref<const PingArgs>,
			ref<editor::agent::CommandOutput> out_
		) {
			++calls;
			out_.setColumns({ "id" });
			out_.addRow({ "pong" });
			return engine::cli::Outcome::eOk;
		}

		[[nodiscard]] static editor::agent::CommandRegistry makeRegistry() {
			auto registry = editor::agent::CommandRegistry {
				[](ref<const std::function<void()>> closure_) { closure_(); }
			};
			registry.add<pingCommand, runPing>(editor::agent::PermissionLevel::eRead);
			return registry;
		}

		static void allow(String, std::function<void(bool)> done_) {
			done_(true);
		}

		static void runAtOnce(std::function<void()> work_) {
			work_();
		}
	};

	inline const auto* const logEnvironment = ::testing::AddGlobalTestEnvironment(new PingFixture::LogEnvironment {});
}
