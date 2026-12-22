#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Molecule/Input/InputText.hpp>
#include <Engine.Reflow.Uikit/Organism/Dialog/Dialog.hpp>

#include "ModalFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace ReflowModule {
	namespace {
		struct DialogFixture :
			public ModalFixture {
			Vector<u32> results;

			[[nodiscard]] DialogSpec spec(const bool modal_ = true) const {
				return DialogSpec {
					.title = "Title",
					.body = nullptr,
					.buttons = { DialogButton { "Cancel", DialogRole::eCancel }, DialogButton { "Ok", DialogRole::ePrimary } },
					.defaultButton = 1u,
					.cancelButton = 0u,
					.modal = modal_
				};
			}

			DialogHandle show(const bool modal_ = true) {
				return showDialog(router, window, spec(modal_), [this](const u32 button_) { results.push_back(button_); });
			}

			[[nodiscard]] sptr<Widget> buttonOf(ref<const DialogHandle> handle_, const u32 idx_) const {
				return find<Widget>(handle_.widget.lock(), "dialog-button-" + std::to_string(idx_));
			}

			[[nodiscard]] static math::vec2 centreOf(ref<const sptr<Widget>> widget_) {
				const auto& state = widget_->getLayoutState();
				return state.layoutOffset + state.layoutSize * 0.5F;
			}
		};
	}

	TEST_F(DialogFixture, DialogButtonsCarryStateSurface) {
		const auto handle = show();
		settle();

		for (auto idx = 0u; idx < 2u; ++idx) {
			const auto button = find<ActionButton>(handle.widget.lock(), "dialog-button-" + std::to_string(idx));
			ASSERT_NE(button, nullptr);

			const auto surface = Cast<Surface>(button->children()->front());
			ASSERT_NE(surface, nullptr);
			/* Cancel keeps the secondary look, Ok is the primary action. */
			const auto expected = idx == 0u ? uikit::UikitComponentNames::button : uikit::UikitComponentNames::primaryButton;
			EXPECT_EQ(surface->component, String { expected });
			EXPECT_TRUE(surface->inheritStates);
		}

		closeDialog(router, handle);
	}

	TEST_F(DialogFixture, ScrimFollowsWindowResize) {
		const auto handle = show();
		settle();
		const auto scrim = find<Widget>(handle.widget.lock(), "dialog-scrim");
		const auto card = find<Widget>(handle.widget.lock(), "dialog-card");
		ASSERT_NE(scrim, nullptr);
		ASSERT_NE(card, nullptr);
		EXPECT_EQ(scrim->getLayoutState().layoutSize, math::vec2(320.F, 240.F));

		window->setClientSize(math::vec2 { 500.F, 400.F });
		ctx.localSize = math::vec2 { 500.F, 400.F };
		settle();
		EXPECT_EQ(scrim->getLayoutState().layoutSize, math::vec2(500.F, 400.F));
		EXPECT_EQ(centreOf(card), math::vec2(250.F, 200.F));

		closeDialog(router, handle);
	}

	TEST_F(DialogFixture, EnterRunsDefault) {
		const auto handle = show();
		settle();
		key(engine::input::key::enter);
		EXPECT_EQ(results, Vector<u32> { 1u });
		EXPECT_FALSE(router.activeModal().has_value());
	}

	TEST_F(DialogFixture, EnterOnFocusedCancelRunsCancel) {
		const auto handle = show();
		settle();
		router.focus(window, buttonOf(handle, 0u));
		key(engine::input::key::enter);
		EXPECT_EQ(results, Vector<u32> { 0u });
		EXPECT_FALSE(router.activeModal().has_value());
	}

	TEST_F(DialogFixture, EnterOnFocusedCancelOfDestructiveConfirmCancels) {
		const auto handle = showDialog(
			router,
			window,
			confirmDialog("Delete", "Sure?", "Delete", true),
			[this](const u32 button_) { results.push_back(button_); }
		);
		settle();
		router.focus(window, buttonOf(handle, 0u));
		key(engine::input::key::enter);
		EXPECT_EQ(results, Vector<u32> { 0u });
	}

	TEST_F(DialogFixture, NonModalFocusesDefault) {
		const auto handle = show(false);
		EXPECT_EQ(window->getFocusTarget(), buttonOf(handle, 1u));
		settle();
		EXPECT_EQ(window->getFocusTarget(), buttonOf(handle, 1u));
		closeDialog(router, handle);
	}

	TEST_F(DialogFixture, PristineEscapeInFieldFocusesDialogThenCancels) {
		const auto input = uikit::makeInputText();
		auto dialog = spec();
		dialog.body = input;
		const auto handle = showDialog(router, window, ::hg::move(dialog), [this](const u32 button_) { results.push_back(button_); });
		settle();
		router.focus(window, input);

		key(engine::input::key::escape);
		EXPECT_EQ(window->getFocusTarget(), handle.widget.lock());
		EXPECT_TRUE(results.empty());

		key(engine::input::key::escape);
		EXPECT_EQ(results, Vector<u32> { 0u });
		EXPECT_FALSE(router.activeModal().has_value());
	}

	TEST_F(DialogFixture, PristineEscapeInNonModalFieldFocusesDialogThenCancels) {
		const auto input = uikit::makeInputText();
		auto dialog = spec(false);
		dialog.body = input;
		const auto handle = showDialog(router, window, ::hg::move(dialog), [this](const u32 button_) { results.push_back(button_); });
		settle();
		router.focus(window, input);

		key(engine::input::key::escape);
		EXPECT_EQ(window->getFocusTarget(), handle.widget.lock());
		EXPECT_TRUE(results.empty());

		key(engine::input::key::escape);
		EXPECT_EQ(results, Vector<u32> { 0u });
	}

	TEST_F(DialogFixture, DirtyEscapeInModalFieldRevertsAndKeepsDialog) {
		const auto input = uikit::makeInputText();
		auto dialog = spec();
		dialog.body = input;
		discard = showDialog(router, window, ::hg::move(dialog), [this](const u32 button_) { results.push_back(button_); });
		settle();
		router.focus(window, input);
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "x" }, false });
		ASSERT_EQ(input->edit().text(), "x");

		EXPECT_TRUE(key(engine::input::key::escape).isConsumed());
		EXPECT_TRUE(input->edit().text().empty());
		EXPECT_TRUE(input->state().isFocus());
		EXPECT_TRUE(results.empty());
		EXPECT_TRUE(router.activeModal().has_value());
	}

	TEST_F(DialogFixture, EscapeRunsCancel) {
		const auto handle = show();
		settle();
		key(engine::input::key::escape);
		EXPECT_EQ(results, Vector<u32> { 0u });
		EXPECT_FALSE(router.activeModal().has_value());
	}

	TEST_F(DialogFixture, FocusStartsOnDefault) {
		const auto handle = show();
		settle();
		ASSERT_NE(buttonOf(handle, 1u), nullptr);
		EXPECT_EQ(window->getFocusTarget(), buttonOf(handle, 1u));
	}

	TEST_F(DialogFixture, QueuedDialogFocusesDefault) {
		const auto first = show();
		const auto second = show();
		settle();
		closeDialog(router, first);
		settle();
		ASSERT_TRUE(router.activeModal().has_value());
		ASSERT_NE(buttonOf(second, 1u), nullptr);
		EXPECT_EQ(window->getFocusTarget(), buttonOf(second, 1u));
		EXPECT_EQ(results, Vector<u32> { 0u });
	}

	TEST_F(DialogFixture, ResultFiresOnce) {
		const auto handle = show();
		settle();
		closeDialog(router, handle);
		closeDialog(router, handle);
		key(engine::input::key::enter);
		EXPECT_EQ(results, Vector<u32> { 0u });
	}

	TEST_F(DialogFixture, ModalBlocksContent) {
		const auto handle = show();
		settle();
		mouse(5, 5, true);
		mouse(5, 5, false);
		EXPECT_TRUE(filtered("down:").empty());
		closeDialog(router, handle);
	}

	TEST_F(DialogFixture, NonModalBlocksNothing) {
		const auto handle = show(false);
		settle();
		EXPECT_FALSE(handle.modal.has_value());
		EXPECT_FALSE(router.activeModal().has_value());
		ASSERT_NE(handle.widget.lock(), nullptr);
		mouse(5, 5, true);
		mouse(5, 5, false);
		EXPECT_EQ(filtered("down:"), (Vector<string> { "down:c", "down:b", "down:a" }));
		closeDialog(router, handle);
		EXPECT_EQ(results, Vector<u32> { 0u });
	}

	TEST_F(DialogFixture, SecondModalQueues) {
		const auto first = show();
		const auto second = show();
		settle();
		ASSERT_TRUE(first.modal.has_value());
		ASSERT_TRUE(second.modal.has_value());
		EXPECT_EQ(router.activeModal()->id, first.modal->id);
		closeDialog(router, first);
		EXPECT_EQ(router.activeModal()->id, second.modal->id);
		closeDialog(router, second);
		EXPECT_FALSE(router.activeModal().has_value());
	}
}
