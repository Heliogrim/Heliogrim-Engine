#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/FieldRow.hpp>

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg;
using namespace hg::engine::reflow;
using namespace ReflowModule;

namespace hg::test {
	namespace keys = ::hg::engine::input::key;

	class ClickCounter :
		public uikit::InputFloat {
	public:
		using uikit::InputFloat::InputFloat;

	public:
		u32 clicks = 0u;

	public:
		void onLabelClick() override {
			++clicks;
		}
	};

	class FieldRow :
		public RouterFixture {
	public:
		sptr<uikit::VerticalLayout> host;
		sptr<uikit::InputFloat> input;
		sptr<uikit::FieldRow> row;

	public:
		void SetUp() override {
			RouterFixture::SetUp();
			build(uikit::makeInputFloat());
		}

		void build(sptr<uikit::InputFloat> input_) {
			host = make_sptr<uikit::VerticalLayout>();
			input = ::hg::move(input_);
			input->setDefaultValue(SomeVal<f64>(1.));
			input->setValue(1.);
			input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 4. });
			const auto control = make_sptr<uikit::Stack>();
			control->addChild(input);
			row = uikit::makeFieldRow("Label", input, control);

			// Without a theme and a font nothing has an extent of its own
			size(host, 100.F);
			size(row->label()->resetButton(), 10.F);
			size(row->messageText(), 10.F);
			size(control, 30.F);
			host->addChild(row);

			const auto root = make_sptr<uikit::VerticalLayout>();
			root->addChild(host);
			mount(root);
			tick(window);
		}

		void commit(const StringView text_) {
			router.focus(window, input);
			text(text_);
			key(keys::enter);
			tick(window);
		}

		[[nodiscard]] static math::fvec2 center(ref<const Widget> widget_) {
			const auto& layout = widget_.getLayoutState();
			return layout.layoutOffset + layout.layoutSize / 2.F;
		}

		void hover(ref<const Widget> widget_) {
			const auto at = center(widget_);
			move(at.x, at.y);
			tick(window);
		}

		void click(ref<const Widget> widget_) {
			const auto at = center(widget_);
			mouse(static_cast<s32>(at.x), static_cast<s32>(at.y), true, ::hg::engine::input::mouse::left);
			mouse(static_cast<s32>(at.x), static_cast<s32>(at.y), false, ::hg::engine::input::mouse::left);
		}

		[[nodiscard]] f32 height() const {
			return row->getLayoutState().layoutSize.y;
		}

		[[nodiscard]] u64 controlChildren() const {
			return row->controlColumn()->children()->size();
		}
	};

	TEST_F(FieldRow, MessageTakesSpaceOnlyWhenShown) {
		const auto before = height();
		const auto control = input->getLayoutState().layoutOffset;
		const auto label = row->label()->getLayoutState().layoutOffset;

		commit("9");

		EXPECT_EQ(row->messageText()->getText(), input->message());
		EXPECT_EQ(controlChildren(), 2uz);
		EXPECT_EQ(height(), before + 10.F);
		EXPECT_EQ(input->getLayoutState().layoutOffset, control);
		EXPECT_EQ(row->label()->getLayoutState().layoutOffset, label);

		commit("3");

		EXPECT_EQ(controlChildren(), 1uz);
		EXPECT_EQ(height(), before);
	}

	TEST_F(FieldRow, OtherMessageReplacesTheShownOne) {
		commit("9");
		const auto first = String { input->message() };

		commit("+");

		EXPECT_NE(input->message(), first);
		EXPECT_EQ(row->messageText()->getText(), input->message());
		EXPECT_EQ(controlChildren(), 2uz);
	}

	TEST_F(FieldRow, HoverShowsReset) {
		const auto reset = row->label()->resetButton();
		input->setValue(2.);
		tick(window);
		EXPECT_FALSE(reset->isEnabled());

		hover(*input);
		EXPECT_TRUE(reset->isEnabled());

		move(250.F, 200.F);
		tick(window);
		EXPECT_FALSE(reset->isEnabled());
	}

	TEST_F(FieldRow, SettledMessageIsGoneAfterRebind) {
		router.focus(window, input);
		text("9");

		input->settleEdit();
		input->setValue(2.);
		tick(window);

		EXPECT_TRUE(input->message().empty());
		EXPECT_EQ(controlChildren(), 1uz);
	}

	TEST_F(FieldRow, ChangedDotClicksLikeTheLabelAndDoesNotReset) {
		const auto counter = make_sptr<ClickCounter>(
			make_sptr<uikit::Stack>(),
			make_sptr<uikit::Text>(),
			make_sptr<uikit::Text>()
		);
		build(counter);
		input->setValue(2.);
		const auto dot = std::static_pointer_cast<uikit::HorizontalLayout>(row->label()->children()->front());
		size(dot, 10.F);
		tick(window);

		click(*dot);
		tick(window);

		EXPECT_EQ(counter->clicks, 1u);
		EXPECT_EQ(input->value(), 2.);
	}

	TEST_F(FieldRow, LabelClickReachesEditableInput) {
		const auto counter = make_sptr<ClickCounter>(
			make_sptr<uikit::Stack>(),
			make_sptr<uikit::Text>(),
			make_sptr<uikit::Text>()
		);
		build(counter);
		size(row->label()->labelText(), 20.F);
		tick(window);

		click(*row->label()->labelText());
		EXPECT_EQ(counter->clicks, 1u);

		input->setValue(2.);
		tick(window);
		hover(*row->label()->resetButton());
		click(*row->label()->resetButton());
		EXPECT_EQ(input->value(), 1.);
		EXPECT_EQ(counter->clicks, 1u);

		input->setReadOnly(true);
		click(*row->label()->labelText());
		EXPECT_EQ(counter->clicks, 1u);
	}

	TEST_F(FieldRow, LabelClickNeedsPressOnLabel) {
		const auto counter = make_sptr<ClickCounter>(
			make_sptr<uikit::Stack>(),
			make_sptr<uikit::Text>(),
			make_sptr<uikit::Text>()
		);
		build(counter);
		size(row->label()->labelText(), 20.F);
		tick(window);

		const auto to = center(*row->label()->labelText());
		const auto releaseOnLabel = [this, to](const math::fvec2 from_) {
			mouse(static_cast<s32>(from_.x), static_cast<s32>(from_.y), true, ::hg::engine::input::mouse::left);
			mouse(static_cast<s32>(to.x), static_cast<s32>(to.y), false, ::hg::engine::input::mouse::left);
		};

		releaseOnLabel(center(*input));
		releaseOnLabel(math::fvec2 { 250.F, 200.F });
		EXPECT_EQ(counter->clicks, 0u);

		click(*row->label()->labelText());
		EXPECT_EQ(counter->clicks, 1u);

		input->setValue(2.);
		tick(window);
		hover(*row->label()->resetButton());
		click(*row->label()->resetButton());
		tick(window);
		click(*row->label()->resetButton());
		EXPECT_EQ(counter->clicks, 1u);
	}

	TEST_F(FieldRow, RightButtonOnLabelOrDotDoesNothing) {
		constexpr auto rightButton = 3u;
		const auto counter = make_sptr<ClickCounter>(
			make_sptr<uikit::Stack>(),
			make_sptr<uikit::Text>(),
			make_sptr<uikit::Text>()
		);
		build(counter);
		input->setValue(2.);
		const auto dot = std::static_pointer_cast<uikit::HorizontalLayout>(row->label()->children()->front());
		size(dot, 10.F);
		size(row->label()->labelText(), 20.F);
		tick(window);

		for (const auto& target : { center(*row->label()->labelText()), center(*dot) }) {
			const auto x = static_cast<s32>(target.x);
			const auto y = static_cast<s32>(target.y);
			mouse(x, y, true, rightButton);
			mouse(x, y, false, rightButton);
			mouse(x, y, true, ::hg::engine::input::mouse::left);
			mouse(x, y, false, rightButton);
		}

		EXPECT_EQ(counter->clicks, 0u);
	}

	TEST_F(FieldRow, InputIsTheControlByDefault) {
		const auto bare = uikit::makeInputFloat();

		const auto own = uikit::makeFieldRow("Label", bare);

		ASSERT_EQ(own->controlColumn()->children()->size(), 1uz);
		EXPECT_EQ(own->controlColumn()->children()->front(), bare);
	}

	TEST_F(FieldRow, WithoutInputShowsOnlyLabelAndControl) {
		const auto control = make_sptr<uikit::VerticalLayout>();

		const auto plain = uikit::makeFieldRow("Label", nullptr, control);
		host->addChild(plain);
		tick(window);

		EXPECT_EQ(plain->label(), nullptr);
		ASSERT_EQ(plain->controlColumn()->children()->size(), 1uz);
		EXPECT_EQ(plain->controlColumn()->children()->front(), control);
	}
}
