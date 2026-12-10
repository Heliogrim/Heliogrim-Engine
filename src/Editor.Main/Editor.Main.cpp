#include <Engine.Common/__macro.hpp>

import Editor.Core;
import Engine.Common;
import Engine.Core;
import Engine.Event;
import Engine.Logging;
import Engine.Core.Schedule;
import Engine.Diagnostics;
import Heliogrim;
import std;

using namespace hg;

using SignalShutdownEvent = ::hg::engine::core::SignalShutdownEvent;

namespace {
	/* `--trace=<seconds>`: records from start-up for that long; 0 or absent records nothing. */
	u32 traceSeconds(const int argc_, char** argv_) {
		constexpr std::string_view flag { "--trace=" };
		for (int i = 1; i < argc_; ++i) {
			if (const std::string_view arg { argv_[i] }; arg.starts_with(flag)) {
				u32 seconds = 0u;
				const auto tail = arg.substr(flag.size());
				const auto end = tail.data() + tail.size();
				if (const auto res = std::from_chars(tail.data(), end, seconds); res.ec != std::errc {} || res.ptr != end) {
					Logger::warn("Ignoring malformed argument `{}`: expected `--trace=<seconds>`.", arg);
					return 0u;
				}
				return seconds;
			}
		}
		return 0u;
	}
}

int main_impl(const int argc_, char** argv_) {
	/**
	 * Pre-Configure Engine Startup
	 */
	HeliogrimStatic::useEngine<editor::EditorEngine>();
	HeliogrimStatic::useSessionGetter<editor::EditorEngine>(&editor::EditorEngine::getPrimaryGameSession);

	/**
	 * Instantiate Engine
	 */
	Heliogrim::instantiate();
	auto engine { Heliogrim::getEngine() };

	/**
	 * Register Shutdown Sequence
	 */
	std::atomic_flag sleepFlag {};
	sleepFlag.test_and_set(std::memory_order::release);

	engine->getEmitter().on<SignalShutdownEvent>(
		[sleepFlag = ptr<std::atomic_flag> { &sleepFlag }](cref<SignalShutdownEvent>) {
			sleepFlag->clear(std::memory_order::relaxed);
			sleepFlag->notify_one();
		}
	);

	/**
	 * Boot Engine
	 */
	engine->preInit();
	engine->init();
	engine->postInit();

	/**
	 * A capture only when `--trace` asks for one; the observability module ends it by deadline.
	 */
	if (const auto seconds = traceSeconds(argc_, argv_); seconds > 0u) {
		auto file = std::filesystem::current_path() / "logs" / "trace.hgtrace";
		auto ec = std::error_code {};
		std::filesystem::create_directories(file.parent_path(), ec);
		if (const auto started = engine::core::schedule::ObservabilityModule::get()->requestCapture(
			::hg::move(file),
			std::chrono::seconds { seconds }
		); not started.has_value()) {
			Logger::warn(engine::diag::render(started.error()));
		}
	}

	engine->start();

	/**
	 * Set thread asleep
	 */
	sleepFlag.wait(true, std::memory_order::consume);

	/**
	 * Shutdown Engine
	 */
	engine->stop();

	engine->shutdown();
	engine->exit();

	/**
	 * Destroy Engine
	 */
	Heliogrim::destroy();

	return 0;
}

int main(int argc_, char** argv_) {
	return main_impl(argc_, argv_);
}

#if defined(_MSC_VER)

#include <Windows.h>

int WinMain(HINSTANCE hInstance_, HINSTANCE hPrevInstance_, char*, int nsCmd_) {
	return main_impl(__argc, __argv);
}

#endif
