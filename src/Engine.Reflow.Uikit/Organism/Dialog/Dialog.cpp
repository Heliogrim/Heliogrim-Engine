#include "Dialog.hpp"

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Atom/Text.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/HorizontalLayout.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/VerticalLayout.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>
#include <Engine.Reflow.Uikit/Exp/KitButton.hpp>
#include <Engine.Reflow.Uikit/Molecule/Layout/Stack.hpp>

#include "../../Molecule/Input/TextEditInput.hpp"

import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// shortcut: card metrics are constants until the theme provides dialog sizes, move them there with the colours.
	constexpr float cardWidth = 320.F;
	constexpr float cardPadding = 12.F;
	constexpr float cardGap = cardPadding;
	constexpr float buttonGap = cardPadding * 0.5F;
	/** Non-modal cards sit this fraction of the client height from the top. */
	constexpr float cardTopFraction = 0.25F;

	[[nodiscard]] ButtonVariant variantOf(const DialogRole role_) {
		if (role_ == DialogRole::ePrimary) {
			return ButtonVariant::ePrimary;
		}

		if (role_ == DialogRole::eDestructive) {
			return ButtonVariant::eDestructive;
		}

		return ButtonVariant::eSecondary;
	}

	[[nodiscard]] ReflowUnit absolute(const float value_);
	[[nodiscard]] ReflowUnit relative(const float value_);

	/**
	 * Root of one dialog: owns the result, which fires once, and answers Enter and Escape bubbling up from the buttons.
	 */
	class DialogRoot final :
		public InheritMeta<DialogRoot, uikit::Stack, uikit::TextEditEscapeStop> {
	public:
		std::function<void(u32)> onResult;
		std::function<void()> close;
		u32 defaultButton = 0u;
		u32 cancelButton = 0u;
		bool done = false;

	public:
		void finish(const u32 button_) {
			if (std::exchange(done, true)) {
				return;
			}

			if (const auto fn = std::exchange(onResult, {})) {
				fn(button_);
			}
		}

		// Result first, then the host goes away, which re-enters finish as a no-op.
		void dismiss(const u32 button_) {
			const auto self = shared_from_this();
			if (done) {
				return;
			}

			finish(button_);
			if (const auto fn = std::exchange(close, {})) {
				fn();
			}
		}

		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override {
			if (event_._key == ::hg::engine::input::key::enter) {
				dismiss(defaultButton);
				return EventReply::handled();
			}

			if (event_._key == ::hg::engine::input::key::escape) {
				dismiss(cancelButton);
				return EventReply::handled();
			}

			return uikit::Stack::invokeOnKeyDown(event_);
		}
	};
}

DialogHandle hg::engine::reflow::uikit::showDialog(
	ref<EventRouter> router_,
	ref<const sptr<Window>> window_,
	mref<DialogSpec> spec_,
	std::function<void(u32)> onResult_
) {
	::hg::assertrt(spec_.defaultButton < spec_.buttons.size());
	::hg::assertrt(spec_.cancelButton < spec_.buttons.size());

	const auto root = make_sptr<DialogRoot>();
	root->onResult = ::hg::move(onResult_);
	root->defaultButton = spec_.defaultButton;
	root->cancelButton = spec_.cancelButton;

	if (spec_.modal) {
		// Full-client root: the host sizes to the root, so the scrim and the centred card follow window resizes through layout.
		root->set<attr::BoxLayout::minWidth>(relative(1.F));
		root->set<attr::BoxLayout::maxWidth>(relative(1.F));
		root->set<attr::BoxLayout::minHeight>(relative(1.F));
		root->set<attr::BoxLayout::maxHeight>(relative(1.F));

		auto scrim = make_sptr<Surface>();
		scrim->component = UikitComponentNames::dialogScrim;
		scrim->setName("dialog-scrim");
		scrim->set<attr::BoxLayout::minWidth>(relative(1.F));
		scrim->set<attr::BoxLayout::minHeight>(relative(1.F));
		root->addChild(::hg::move(scrim));
	}

	auto card = make_sptr<uikit::Stack>();
	card->setName("dialog-card");
	card->set<attr::BoxLayout::minWidth>(absolute(cardWidth));
	card->set<attr::BoxLayout::maxWidth>(absolute(cardWidth));

	auto background = make_sptr<Surface>();
	background->component = UikitComponentNames::dialogCard;
	card->addChild(::hg::move(background));

	auto column = make_sptr<VerticalLayout>();
	column->set<attr::BoxLayout::padding>(Padding { cardPadding });
	column->set<attr::FlexLayout::rowGap>(cardGap);
	card->addChild(column);

	auto title = make_sptr<Text>();
	title->setText(string { spec_.title });
	column->addChild(::hg::move(title));

	if (spec_.body != nullptr) {
		column->addChild(spec_.body);
	}

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::FlexLayout::colGap>(buttonGap);
	column->addChild(row);

	auto buttons = Vector<sptr<Widget>> {};
	for (auto idx = 0uz; idx < spec_.buttons.size(); ++idx) {
		auto button = makeKitButton(
			KitButtonOptions {
				.variant = variantOf(spec_.buttons[idx].role),
				.label = spec_.buttons[idx].label,
				.onClick = [weak = wptr<DialogRoot> { root }, idx]() {
					if (const auto self = weak.lock()) {
						self->dismiss(static_cast<u32>(idx));
					}
				}
			}
		);
		button->setName("dialog-button-" + std::to_string(idx));
		row->addChild(button);
		buttons.push_back(::hg::move(button));
	}

	root->addChild(::hg::move(card));

	auto handle = DialogHandle { .modal = None, .widget = root };
	const auto cancel = spec_.cancelButton;

	if (spec_.modal) {
		auto focusDefault = [&router = router_, window = wptr<Window> { window_ }, button = spec_.defaultButton < buttons.size()
			                                                                                 ? buttons[spec_.defaultButton]
			                                                                                 : sptr<Widget> {}]() {
			if (const auto locked = window.lock(); locked != nullptr && button != nullptr) {
				router.focus(locked, button);
			}
		};

		const auto modal = router_.openModal(
			window_,
			root,
			[weak = wptr<DialogRoot> { root }, cancel]() {
				if (const auto self = weak.lock()) {
					self->finish(cancel);
				}
			},
			::hg::move(focusDefault)
		);
		root->close = [router = &router_, modal]() { router->closeModal(modal); };
		handle.modal = modal;

	} else {
		const auto client = window_->getClientSize();
		// shortcut: the card has a fixed width, so it centres horizontally without a layout pass and sits at a quarter of the height.
		const auto host = make_sptr<Host>(
			static_cast<sptr<Widget>>(root),
			math::vec2 { std::max((client.x - cardWidth) * 0.5F, 0.F), client.y * cardTopFraction },
			client
		);
		discard = window_->requestLayer(LayerBand::eDialog, host);
		root->setParent(host);
		host->markAsPending(true, true);
		router_.focus(window_, buttons[spec_.defaultButton]);
		root->close = [weak = wptr<Window> { window_ }, host = wptr<Host> { host }]() {
			const auto window = weak.lock();
			const auto locked = host.lock();
			if (window != nullptr && locked != nullptr) {
				window->dropLayer(locked.get());
			}
		};
	}

	return handle;
}

void hg::engine::reflow::uikit::closeDialog(ref<EventRouter>, ref<const DialogHandle> handle_) {
	// Closing dismisses with the cancel button, which is a no-op once a result fired.
	if (const auto root = Cast<DialogRoot>(handle_.widget.lock())) {
		root->dismiss(root->cancelButton);
	}
}

DialogSpec hg::engine::reflow::uikit::confirmDialog(
	const StringView title_,
	const StringView text_,
	const StringView confirm_,
	const bool destructive_
) {
	auto text = make_sptr<Text>();
	text->setText(string { text_ });

	auto spec = DialogSpec {
		.title = String { title_ },
		.body = ::hg::move(text),
		.buttons = {},
		.defaultButton = 1u,
		.cancelButton = 0u
	};
	spec.buttons.push_back(DialogButton { "Cancel", DialogRole::eCancel });
	spec.buttons.push_back(DialogButton { String { confirm_ }, destructive_ ? DialogRole::eDestructive : DialogRole::ePrimary });
	return spec;
}

/**/

namespace {
	ReflowUnit absolute(const float value_) {
		return ReflowUnit { .type = ReflowUnitType::eAbsolute, .value = value_ };
	}

	ReflowUnit relative(const float value_) {
		return ReflowUnit { .type = ReflowUnitType::eRelative, .value = value_ };
	}
}
