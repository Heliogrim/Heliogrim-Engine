#include "Edit.hpp"

#include "ActionManager.hpp"

import Engine.Common;
import Engine.Core;
import Engine.Scheduler;
import std;

using namespace hg::editor;
using namespace hg;

Result<void, std::runtime_error> editor::applyEdit(FnRef<void()> edit_) {
	const auto manager = engine::Engine::getEngine()->getModules().getSubModule(ActionDepKey);
	if (manager == nullptr) {
		return Unexpected { std::runtime_error { "No action manager module present." } };
	}

	auto result = Result<void, std::runtime_error> {};
	auto done = engine::scheduler::Signal {};

	const auto accepted = static_cast<ptr<ActionManager>>(manager)->submitEdit(
		[&] {
			try {
				edit_();
			} catch (const std::exception& error) {
				result = Unexpected { std::runtime_error { error.what() } };
			} catch (...) {
				result = Unexpected { std::runtime_error { "The edit failed with an unknown exception." } };
			}
			done.set();
		}
	);
	if (not accepted) {
		return Unexpected { std::runtime_error { "The edit was refused: the editor is stopping." } };
	}

	done.wait();
	return result;
}
