#if defined(_MSC_VER)
#include <Windows.h>
#endif

#include <Engine.Common/__macro.hpp>

#include "Arguments.hpp"

import Editor.Core;
import Engine.Cli;
import Engine.Common;
import Engine.Core;
import Engine.Event;
import Engine.Logging;
import Engine.Observability.Schedule;
import Heliogrim;
import std;

using namespace hg;

using SignalShutdownEvent = ::hg::engine::core::SignalShutdownEvent;

int main_impl(const int argc_, char** argv_) {
	/**
	 * Parse the command line first: bad usage and `--help` end here, before anything of the engine exists.
	 */
	const auto tokens = engine::cli::tokensOf(argc_, argv_);
	const auto arguments = engine::cli::parseCommandLine(
		tokens,
		"Heliogrim-Editor",
		editor::editorCommand,
		engine::cli::Streams::standard()
	);
	if (not arguments.has_value()) {
		return arguments.error();
	}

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
	engine::ObservabilityModule::get()->captureFor(
		std::chrono::seconds { arguments->args().trace },
		std::filesystem::current_path() / "logs"
	);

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

int WinMain(HINSTANCE hInstance_, HINSTANCE hPrevInstance_, char*, int nsCmd_) {
	return main_impl(__argc, __argv);
}

#endif
