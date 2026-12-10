#include "InputBindingProvider.hpp"

#include <Engine.Common/__macro.hpp>
#include <SDL3/SDL_keycode.h>

import Editor.Action;
import Editor.UI.Main;
import Editor.UI.Service;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Logging;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace uikit = hg::engine::reflow::uikit;

/**/

static Opt<ref<const service::InputBindingList>> resolveInputBindings(ref<const String> key_);

static wptr<uikit::NotificationCenter> resolveNotificationCenter();

static void postNotice(wptr<uikit::NotificationCenter> center_, uikit::NoticeSeverity severity_, String title_, String description_);

/**/

InputBindingProvider::InputBindingProvider() :
	CompoundWidget(ReflowClassList {}, nullptr),
	_input_binding_key(service::general_input_binding_list),
	_input_bindings(resolveInputBindings(_input_binding_key)) {
	// Sinks lock per call: a done_ may run after EditorUI::stop() destroyed the centre.
	auto center = resolveNotificationCenter();

	_onError = [center](mref<engine::diag::Diagnostic> diagnostic_) {
		if (center.expired()) {
			IM_CORE_ERRORF("Action binding failed: {}", diagnostic_.message());
			return;
		}

		postNotice(center, uikit::NoticeSeverity::eError, "Action failed", String { diagnostic_.message() });
	};
	_onDone = [center](const StringView label_, const bool ok_, const StringView error_) {
		postNotice(
			center,
			ok_ ? uikit::NoticeSeverity::eSuccess : uikit::NoticeSeverity::eError,
			ok_ ? std::format("{} done", label_) : std::format("{} failed", label_),
			String { error_ }
		);
	};
}

InputBindingProvider::InputBindingProvider(mref<SharedPtr<Widget>> content_) :
	CompoundWidget(::hg::move(content_), ReflowClassList {}, nullptr) {}

InputBindingProvider::InputBindingProvider(
	Opt<ref<const service::InputBindingList>> bindings_,
	std::function<void(mref<engine::diag::Diagnostic>)> onError_,
	std::function<void(const StringView label_, const bool ok_, const StringView error_)> onDone_
) :
	CompoundWidget(ReflowClassList {}, nullptr),
	_input_bindings(::hg::move(bindings_)),
	_onError(::hg::move(onError_)),
	_onDone(::hg::move(onDone_)) {}

InputBindingProvider::~InputBindingProvider() = default;

string InputBindingProvider::getTag() const noexcept {
	return std::format(R"(InputBindingProvider <{:#x}>)", reinterpret_cast<u64>(this));
}

void InputBindingProvider::setContent(mref<SharedPtr<Widget>> content_) {
	content_->setParent(shared_from_this());
	auto prev = _children.setChild(::hg::move(content_));
	prev->setParent(nullptr);
	markAsPending(true, true);
}

engine::reflow::EventReply InputBindingProvider::invokeOnBlur(cref<engine::reflow::FocusEvent> event_) {
	_state.unset(WidgetStateFlagBits::eFocus);
	// Note: markAsPending(false, false);
	return CompoundWidget::invokeOnBlur(event_);
}
engine::reflow::EventReply InputBindingProvider::invokeOnFocus(cref<engine::reflow::FocusEvent> event_) {
	_state.set(WidgetStateFlagBits::eFocus);
	// Note: markAsPending(false, false);
	return CompoundWidget::invokeOnFocus(event_);
}

engine::reflow::EventReply InputBindingProvider::invokeOnKeyDown(ref<const engine::reflow::KeyboardEvent> event_) {

	if (_input_bindings == None) {
		return CompoundWidget::invokeOnKeyDown(event_);
	}

	auto currentKeySet = InlineAutoArray<u32, 4> {};
	if (event_._modifier & SDL_KMOD_CTRL) {
		currentKeySet.emplace_back(SDL_KMOD_CTRL);
	}
	if (event_._modifier & SDL_KMOD_SHIFT) {
		currentKeySet.emplace_back(SDL_KMOD_SHIFT);
	}
	currentKeySet.emplace_back(engine::input::key::lowerKey(event_._key));

	auto matched = _input_bindings->invokeLabelled(currentKeySet);
	if (matched == None) {
		return CompoundWidget::invokeOnKeyDown(event_);
	}

	auto& [label, maybeAction] = matched.value();

	// A matched binding consumes the key even when it fails; the failure is the user's answer.
	if (not maybeAction.has_value()) {
		if (_onError) {
			_onError(::hg::move(maybeAction.error()));

		} else {
			IM_CORE_ERRORF("Action binding failed: {}", maybeAction.error().message());
		}
		return EventResponse::eConsumed;
	}

	// done_ runs later on a scheduler task; it owns copies, never the provider.
	editor::applyDeferred(
		::hg::move(maybeAction.value()),
		[onDone = _onDone, label = ::hg::move(label)](ref<const Result<void, std::runtime_error>> result_) {
			if (onDone) {
				onDone(label, result_.has_value(), result_.has_value() ? StringView {} : StringView { result_.error().what() });
			}
		}
	);
	return EventResponse::eConsumed;
}

/**/

Opt<ref<const service::InputBindingList>> resolveInputBindings(ref<const String> key_) {
	const auto subModule = engine::Engine::getEngine()->getModules().getSubModule(editor::EditorUIDepKey);
	return subModule != nullptr ?
		static_cast<const ptr<const editor::EditorUI>>(subModule.get())->getEditorServices().inputService->getInputBindings(key_) :
		None;
}

wptr<uikit::NotificationCenter> resolveNotificationCenter() {
	const auto subModule = engine::Engine::getEngine()->getModules().getSubModule(editor::EditorUIDepKey);
	return subModule != nullptr ?
		wptr<uikit::NotificationCenter> { static_cast<const ptr<const editor::EditorUI>>(subModule.get())->notificationCenter() } :
		wptr<uikit::NotificationCenter> {};
}

void postNotice(wptr<uikit::NotificationCenter> center_, const uikit::NoticeSeverity severity_, String title_, String description_) {
	// Lock on the UI queue side so the last owning reference is never dropped on a scheduler thread.
	UiQueue::get().post(
		[center_ = ::hg::move(center_), severity_, title = ::hg::move(title_), description = ::hg::move(description_)]() mutable {
			const auto center = center_.lock();
			if (center == nullptr) {
				return;
			}

			center->post(
				uikit::Notice {
					.id = 0uLL,
					.severity = severity_,
					.origin = uikit::NoticeOrigin::eUser,
					.title = ::hg::move(title),
					.description = ::hg::move(description),
					.actions = {},
					.progress = nullptr,
					.group = {},
					.count = 1u,
					.posted = std::chrono::steady_clock::now()
				}
			);
		}
	);
}
