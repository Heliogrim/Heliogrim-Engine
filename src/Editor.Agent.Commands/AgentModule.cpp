#include <filesystem>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "AgentModule.hpp"

#include "Commands.hpp"

import Editor.Action;
import Editor.Agent;
import Editor.Agent.Protocol;
import Editor.UI.Main;
import Engine.Async;
import Engine.Common;
import Engine.Config;
import Engine.Core;
import Engine.Logging;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Engine.Scheduler;
import std;

using namespace hg::editor::agent;
using namespace hg;

namespace {
	void runAtSafePoint(ref<const std::function<void()>> closure_);

	void askUser(String clientName_, std::function<void(bool allowed_)> done_);

	void postApprovalToast(ref<const String> clientName_, ref<const std::function<void(bool allowed_)>> done_);

	void postNameTakenNotice();
}

AgentModule::AgentModule(ref<engine::Engine> engine_) :
	engine::core::SubModule(std::addressof(engine_)),
	_deps(),
	_endpoint() {
	_deps.insert({ .key = ActionDepKey, .order = engine::core::SubModuleOrder::eSuccessor, .required = true });
	_deps.insert({ .key = EditorUIDepKey, .order = engine::core::SubModuleOrder::eSuccessor, .required = true });
}

AgentModule::~AgentModule() = default;

engine::core::DependencyKey AgentModule::moduleKey() const noexcept {
	return AgentDepKey;
}

ref<const CompactSet<engine::core::SubModuleDependency>> AgentModule::dependencies() const noexcept {
	return _deps;
}

void AgentModule::setup() {}

void AgentModule::start() {

	const auto base = _engine->getConfig().getTyped<Utf8String>(engine::cfg::ProjectConfigProperty::eLocalBasePath);
	if (not base.has_value() || not base->has_value()) {
		::hg::Logger::warn("Agent interface is off: the project has no base path");
		return;
	}

	const auto projectRoot = std::filesystem::path { base->value() };
	auto registry = CommandRegistry { &runAtSafePoint, toByteString(base->value()) };
	registerCommands(registry);

	auto endpoint = make_uptr<PipeEndpoint>(
		projectRoot,
		std::move(registry),
		&askUser,
		[](std::function<void()> work_) { engine::scheduler::exec(std::move(work_)); }
	);

	const auto started = endpoint->start();
	if (not started.has_value()) {
		::hg::Logger::warn("Agent interface is off: {}", started.error().message());
		if (started.error().code() == &hg::editor::agent::codes::agt("pipe-name-taken")) {
			postNameTakenNotice();
		}
		return;
	}

	_endpoint = std::move(endpoint);
}

void AgentModule::stop() {
	/* only joins the pipe thread: no stage is posted to or waited on */
	if (_endpoint != nullptr) {
		_endpoint->stop();
	}
}

void AgentModule::destroy() {
	_endpoint.reset();
}

/**/

namespace {
	void runAtSafePoint(ref<const std::function<void()>> closure_) {
		/* the registry reports a closure that did not run */
		const auto applied = editor::applyEdit(closure_);
		if (not applied.has_value()) {
			::hg::Logger::warn("Agent command did not reach a safe point: {}", applied.error().what());
		}
	}

	void askUser(String clientName_, std::function<void(bool allowed_)> done_) {
		engine::reflow::UiQueue::get().post(
			[clientName = std::move(clientName_), done = std::move(done_)]() mutable {
				postApprovalToast(clientName, done);
			}
		);
	}

	void postApprovalToast(ref<const String> clientName_, ref<const std::function<void(bool allowed_)>> done_) {

		/* without a toast nobody answers and the endpoint's limit refuses */
		const auto ui = editor::EditorUI::getEditorUI();
		if (not ui.has_value()) {
			return;
		}

		const auto center = ui->notificationCenter();
		if (center == nullptr) {
			return;
		}

		auto notice = engine::reflow::uikit::Notice {};
		notice.severity = engine::reflow::uikit::NoticeSeverity::eWarning;
		notice.origin = engine::reflow::uikit::NoticeOrigin::eUser;
		notice.title = std::format("Allow {} to read this project?", clientName_);
		notice.posted = std::chrono::steady_clock::now();
		/* a card with progress never fades; it is closed here once answered or overdue */
		notice.progress = make_sptr<engine::reflow::uikit::NoticeProgress>();

		/* one request waits at a time: an older card belongs to a client that left; runs on the UI queue only */
		static auto closePrevious = std::function<void()> {};
		if (closePrevious) {
			closePrevious();
		}

		const auto id = make_sptr<u64>(0);
		const auto ticker = make_sptr<u64>(0);
		const auto closed = make_sptr<bool>(false);
		const auto close = std::function<void()> {
			[weak = wptr<engine::reflow::uikit::NotificationCenter> { center }, id, ticker, closed, title = notice.title] {
				if (std::exchange(*closed, true)) {
					return;
				}

				engine::reflow::UiQueue::get().removeTicker(*ticker);
				if (const auto alive = weak.lock()) {
					alive->complete(*id, engine::reflow::uikit::NoticeSeverity::eWarning, title, {});
					alive->dismiss(*id);
				}
			}
		};

		/* Refuse comes first: a click on the card itself runs the first action */
		notice.actions.push_back(
			{ "Refuse", [done_, close] {
				done_(false);
				close();
			} }
		);
		notice.actions.push_back(
			{ "Allow", [done_, close] {
				done_(true);
				close();
			} }
		);

		const auto deadline = notice.posted + connectApprovalLimit;
		*id = center->post(std::move(notice));
		*ticker = engine::reflow::UiQueue::get().addTicker(
			[close, deadline] {
				if (std::chrono::steady_clock::now() >= deadline) {
					close();
				}
			}
		);
		closePrevious = close;
	}

	void postNameTakenNotice() {

		engine::reflow::UiQueue::get().post(
			[] {
				const auto ui = editor::EditorUI::getEditorUI();
				if (not ui.has_value()) {
					return;
				}

				const auto center = ui->notificationCenter();
				if (center == nullptr) {
					return;
				}

				auto notice = engine::reflow::uikit::Notice {};
				notice.severity = engine::reflow::uikit::NoticeSeverity::eWarning;
				notice.title = "Agent interface is off: another editor has this project open";
				notice.posted = std::chrono::steady_clock::now();
				center->post(std::move(notice));
			}
		);
	}
}
