#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>

#include "../Engine.Scheduler.Test/TestSchedulerEngine.hpp"

import Editor.Action;
import Editor.Core;
import Editor.UI;
import Editor.UI.Service;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Engine.Scheduler;
import std;

using namespace hg::editor::ui;
using namespace hg::editor;
using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		using namespace std::chrono_literals;

		constexpr auto ctrlMod = 0x00C0u;
		constexpr auto shiftMod = 0x0003u;

		[[nodiscard]] service::InputBinding binding(
			String label_,
			InlineAutoArray<u32, 4> keys_,
			std::function<Result<Arci<Action>, engine::diag::Diagnostic>()> invoke_
		) {
			return service::InputBinding {
				.label = ::hg::move(label_),
				.binding = ::hg::move(keys_),
				.condition = {},
				.invoke = ::hg::move(invoke_)
			};
		}
	}

	class InputBindingProvider :
		public ::testing::Test {
	public:
		inline static UniquePtr<test::TestSchedulerEngine> runtime {};

		static void SetUpTestSuite() {
			runtime = make_uptr<test::TestSchedulerEngine>(2u);
			runtime->preInit();
			runtime->init();
			runtime->postInit();
			runtime->start();
		}

		static void TearDownTestSuite() {
			runtime->stop();
			runtime->shutdown();
			runtime->exit();
			runtime.reset();
		}
	};

	TEST_F(InputBindingProvider, ErrorCallsSink) {
		auto list = service::InputBindingList {};
		list.addBinding(
			binding(
				"Fail",
				{ ctrlMod, 's' },
				[]() -> Result<Arci<Action>, engine::diag::Diagnostic> { return engine::diag::Diagnostic::error(editor::codes::edt("no-root-level"), "no universe"); }
			)
		);

		auto calls = 0u;
		auto message = String {};
		auto provider = ui::InputBindingProvider {
			Opt<ref<const service::InputBindingList>> { list },
			[&](mref<engine::diag::Diagnostic> diag_) {
				++calls;
				message = String { diag_.message() };
			},
			{}
		};

		auto event = engine::input::event::KeyboardEvent { 's', true, ctrlMod };
		const auto reply = provider.invokeOnKeyDown(event);
		EXPECT_EQ(reply.response, EventResponse::eConsumed);
		EXPECT_EQ(calls, 1u);
		EXPECT_EQ(message, "no universe");
	}

	TEST_F(InputBindingProvider, ShiftedLetterMatchesLowerBinding) {
		auto list = service::InputBindingList {};
		auto invoked = 0u;
		list.addBinding(
			binding(
				"Save all",
				{ ctrlMod, shiftMod, 's' },
				[&]() -> Result<Arci<Action>, engine::diag::Diagnostic> {
					++invoked;
					return engine::diag::Diagnostic::error(editor::codes::edt("no-root-level"), "stop");
				}
			)
		);

		auto calls = 0u;
		auto provider = ui::InputBindingProvider {
			Opt<ref<const service::InputBindingList>> { list },
			[&](mref<engine::diag::Diagnostic>) { ++calls; },
			{}
		};

		// Ctrl+Shift+S arrives as the upper-case key.
		auto event = engine::input::event::KeyboardEvent { 0x53u, true, ctrlMod | shiftMod };
		provider.invokeOnKeyDown(event);
		EXPECT_EQ(invoked, 1u);
		EXPECT_EQ(calls, 1u);
	}

	TEST_F(InputBindingProvider, DoneOutlivesProvider) {
		auto list = service::InputBindingList {};
		list.addBinding(
			binding(
				"Save",
				{ ctrlMod, 's' },
				[] { return Arci<DelegateAction>::create([] {}, [] {}).into<Action>(); }
			)
		);

		auto done = std::make_shared<std::promise<void>>();
		auto ok = std::make_shared<std::atomic_bool>(true);
		auto label = std::make_shared<String>();
		auto finished = done->get_future();
		{
			auto provider = std::make_unique<ui::InputBindingProvider>(
				Opt<ref<const service::InputBindingList>> { list },
				std::function<void(mref<engine::diag::Diagnostic>)> {},
				[done, ok, label](const StringView label_, const bool ok_, StringView) {
					*label = String { label_ };
					*ok = ok_;
					done->set_value();
				}
			);
			auto event = engine::input::event::KeyboardEvent { 's', true, ctrlMod };
			provider->invokeOnKeyDown(event);
			provider.reset();
		}

		ASSERT_EQ(finished.wait_for(5s), std::future_status::ready);

		// No action manager module is registered, so the deferred apply reports a failure.
		EXPECT_FALSE(ok->load());
		EXPECT_EQ(*label, "Save");
	}

	TEST_F(InputBindingProvider, FailureWithoutErrorSinkStillConsumes) {
		auto list = service::InputBindingList {};
		list.addBinding(
			binding(
				"Fail",
				{ ctrlMod, 's' },
				[]() -> Result<Arci<Action>, engine::diag::Diagnostic> { return engine::diag::Diagnostic::error(editor::codes::edt("no-root-level"), "no universe"); }
			)
		);

		auto provider = ui::InputBindingProvider {
			Opt<ref<const service::InputBindingList>> { list },
			std::function<void(mref<engine::diag::Diagnostic>)> {},
			{}
		};

		auto event = engine::input::event::KeyboardEvent { 's', true, ctrlMod };
		EXPECT_EQ(provider.invokeOnKeyDown(event).response, EventResponse::eConsumed);
	}

	TEST_F(InputBindingProvider, ApplyWithoutDoneSinkIsHarmless) {
		auto list = service::InputBindingList {};
		auto released = std::make_shared<std::promise<void>>();
		auto finished = released->get_future();
		list.addBinding(
			binding(
				"Save",
				{ ctrlMod, 's' },
				[released] {
					// The deferred task owns the action and drops it after the (empty) sink call; its destruction is the completion signal.
					auto guard = std::shared_ptr<void> { nullptr, [released](void*) { released->set_value(); } };
					return Arci<DelegateAction>::create([guard] {}, [] {}).into<Action>();
				}
			)
		);

		auto provider = ui::InputBindingProvider {
			Opt<ref<const service::InputBindingList>> { list },
			std::function<void(mref<engine::diag::Diagnostic>)> {},
			{}
		};

		auto event = engine::input::event::KeyboardEvent { 's', true, ctrlMod };
		EXPECT_EQ(provider.invokeOnKeyDown(event).response, EventResponse::eConsumed);
		ASSERT_EQ(finished.wait_for(5s), std::future_status::ready);
	}

	TEST_F(InputBindingProvider, LowerKeyFoldsUpperCaseWithoutShiftModifier) {
		auto list = service::InputBindingList {};
		auto invoked = 0u;
		list.addBinding(
			binding(
				"Fail",
				{ ctrlMod, 's' },
				[&]() -> Result<Arci<Action>, engine::diag::Diagnostic> {
					++invoked;
					return engine::diag::Diagnostic::error(editor::codes::edt("no-root-level"), "stop");
				}
			)
		);

		auto provider = ui::InputBindingProvider { Opt<ref<const service::InputBindingList>> { list }, [](mref<engine::diag::Diagnostic>) {}, {} };

		auto event = engine::input::event::KeyboardEvent { 'S', true, ctrlMod };
		provider.invokeOnKeyDown(event);
		EXPECT_EQ(invoked, 1u);
	}

	TEST_F(InputBindingProvider, ListInvokeLabelledReturnsLabelOrNone) {
		auto list = service::InputBindingList {};
		list.addBinding(binding("Save", { ctrlMod, 's' }, [] { return Arci<DelegateAction>::create([] {}, [] {}).into<Action>(); }));

		auto hit = InlineAutoArray<u32, 4> { ctrlMod, 's' };
		const auto matched = list.invokeLabelled(hit);
		ASSERT_TRUE(matched.has_value());
		EXPECT_EQ(matched->first, "Save");
		EXPECT_TRUE(matched->second.has_value());

		auto miss = InlineAutoArray<u32, 4> { 'x' };
		EXPECT_FALSE(list.invokeLabelled(miss).has_value());
	}

	TEST_F(InputBindingProvider, FocusedFieldLeavesSaveToBinding) {
		auto invoked = 0u;
		auto list = service::InputBindingList {};
		list.addBinding(
			binding(
				"Save",
				{ ctrlMod, 's' },
				[&]() -> Result<Arci<Action>, engine::diag::Diagnostic> {
					++invoked;
					return engine::diag::Diagnostic::error(editor::codes::edt("no-root-level"), "stop");
				}
			)
		);
		auto provider = ui::InputBindingProvider { Opt<ref<const service::InputBindingList>> { list }, [](mref<engine::diag::Diagnostic>) {}, {} };

		const auto field = uikit::makeInputText();
		field->state().set(WidgetStateFlagBits::eFocus);
		field->invokeOnFocus(FocusEvent { field });

		// The provider only sees what the focused field leaves unhandled, as in key bubbling.
		const auto event = engine::input::event::KeyboardEvent { 's', true, ctrlMod };
		ASSERT_EQ(field->invokeOnKeyDown(event).response, EventResponse::eUnhandled);
		provider.invokeOnKeyDown(event);

		EXPECT_EQ(invoked, 1u);
	}

	TEST_F(InputBindingProvider, FocusedFieldConsumesCopy) {
		auto invoked = 0u;
		auto list = service::InputBindingList {};
		list.addBinding(
			binding(
				"Copy",
				{ ctrlMod, 'c' },
				[&]() -> Result<Arci<Action>, engine::diag::Diagnostic> {
					++invoked;
					return engine::diag::Diagnostic::error(editor::codes::edt("no-root-level"), "stop");
				}
			)
		);
		auto provider = ui::InputBindingProvider { Opt<ref<const service::InputBindingList>> { list }, [](mref<engine::diag::Diagnostic>) {}, {} };

		const auto field = uikit::makeInputText();
		field->state().set(WidgetStateFlagBits::eFocus);
		field->invokeOnFocus(FocusEvent { field });

		const auto event = engine::input::event::KeyboardEvent { 'c', true, ctrlMod };
		// As in key bubbling: the provider is only called for what the field leaves unhandled.
		const auto reply = field->invokeOnKeyDown(event);
		if (reply.response == EventResponse::eUnhandled) {
			provider.invokeOnKeyDown(event);
		}

		EXPECT_EQ(reply.response, EventResponse::eConsumed);
		EXPECT_EQ(invoked, 0u);

		// The binding is live, so the field is what kept the key from it.
		provider.invokeOnKeyDown(event);
		EXPECT_EQ(invoked, 1u);
	}
}
