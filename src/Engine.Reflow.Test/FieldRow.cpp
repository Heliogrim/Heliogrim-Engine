#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/FieldRow.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/InputCheckbox.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/InputDropdown.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/InputText.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/UnitField.hpp>

#include "RouterFixture.hpp"
#include "WidgetTestKit.hpp"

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

	class MessageSource :
		public uikit::InputFloat {
	public:
		using uikit::InputFloat::InputFloat;

	public:
		void note(const StringView note_) {
			settleMessage(String { note_ });
		}
	};

	class FieldRow :
		public RouterFixture {
	public:
		sptr<uikit::VerticalLayout> host;
		sptr<uikit::InputFloat> input;
		sptr<uikit::FieldRow> row;

		sptr<uikit::InputFloat> number;
		sptr<uikit::InputDropdown> unit;
		Vector<String> order;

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

		// Number (default 10) and unit (default 0) in one row, both unchanged; order records their commits.
		// The recorders pass the event on, so a test can add a listener of its own
		void buildUnitRow() {
			number = uikit::makeInputFloat();
			number->setDefaultValue(SomeVal<f64>(10.));
			number->setValue(10.);
			unit = uikit::makeInputDropdown(Vector<String> { "m", "cm" });
			unit->setDefaultValue(SomeVal<u32>(0u));

			row = uikit::makeFieldRow(
				"Intensity",
				Vector<SharedPtr<InputBase>> { number, unit },
				uikit::makeUnitField(number, unit)
			);
			host->addChild(row);
			tick(window);

			::hg::discard = number->onInputChange([this](ref<const InputChangeEvent>) {
				order.emplace_back("number");
				return EventResponse::eUnhandled;
			});
			::hg::discard = unit->onInputChange([this](ref<const InputChangeEvent>) {
				order.emplace_back("unit");
				return EventResponse::eUnhandled;
			});
		}

		[[nodiscard]] static bool showsDot(ref<const uikit::FieldRow> row_) {
			return not row_.label()->children()->front()->children()->empty();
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
			// the control line, and the message line while a message shows
			return (*row->children())[1uz]->children()->size();
		}
	};

	TEST_F(FieldRow, RowFillsItsColumn) {
		const auto vec = uikit::makeInputVec(3u, "m", make_sptr<uikit::Image>());
		const auto filled = uikit::makeFieldRow("Position", vec);
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 300.F });
		column->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, 300.F });
		column->addChild(filled);
		filled->setParent(column);
		window->setClientSize(math::vec2 { 400.F, 240.F });

		mount(column);
		tick(window);

		const auto& outer = filled->getLayoutState();
		EXPECT_FLOAT_EQ(outer.layoutSize.x, 300.F);
		for (u32 i = 0u; i < 3u; ++i) {
			const auto& axis = vec->axis(i)->getLayoutState();
			EXPECT_GT(axis.layoutSize.x, 0.F) << i;
			EXPECT_LE(axis.layoutOffset.x + axis.layoutSize.x, outer.layoutOffset.x + outer.layoutSize.x) << i;
		}
	}

	TEST_F(FieldRow, LabelIsCentredToATallerControl) {
		const auto control = make_sptr<uikit::VerticalLayout>();
		control->set<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, 80.F });
		const auto tall = uikit::makeFieldRow("Position", Vector<sptr<InputBase>> {}, control);
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(tall);
		tall->setParent(column);
		window->setClientSize(math::vec2 { 400.F, 240.F });
		mount(column);
		tick(window);

		const auto line = Cast<uikit::VerticalLayout>((*tall->children())[1uz])->children()->front();
		const auto cell = line->children()->front();
		const auto& label = (*cell->children()->front()->children())[0uz]->getLayoutState();
		const auto& outer = control->getLayoutState();
		ASSERT_GE(outer.layoutSize.y, 80.F);
		EXPECT_NEAR(
			label.layoutOffset.y + label.layoutSize.y * 0.5F, outer.layoutOffset.y + outer.layoutSize.y * 0.5F, 0.5F
		);
	}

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

	TEST_F(FieldRow, AnyChangedInputShowsTheDot) {
		buildUnitRow();
		EXPECT_FALSE(showsDot(*row));

		number->setValue(11.);
		row->label()->tick();
		EXPECT_TRUE(showsDot(*row));

		number->setValue(10.);
		unit->setValue(1u);
		row->label()->tick();
		EXPECT_TRUE(showsDot(*row));

		unit->setValue(0u);
		row->label()->tick();
		EXPECT_FALSE(showsDot(*row));
	}

	TEST_F(FieldRow, OneResetCoversNumberAndUnit) {
		buildUnitRow();
		unit->setValue(1u);
		row->label()->tick();
		EXPECT_TRUE(showsDot(*row));

		row->label()->resetButton()->onClick();
		// The number was not changed
		EXPECT_EQ(order, (Vector<String> { "unit" }));
		row->label()->tick();
		EXPECT_FALSE(showsDot(*row));

		order.clear();
		number->setValue(11.);
		unit->setValue(1u);
		row->label()->resetButton()->onClick();
		EXPECT_EQ(order, (Vector<String> { "unit", "number" }));
		EXPECT_EQ(number->value(), 10.);
		EXPECT_EQ(unit->value(), 0u);
	}

	TEST_F(FieldRow, ResetAsksTheNumberAfterTheUnitConvertedIt) {
		buildUnitRow();
		number->setValue(1000.);
		unit->setValue(1u);
		::hg::discard = unit->onInputChange([this](ref<const InputChangeEvent>) {
			number->setValue(10.);
			return EventResponse::eConsumed;
		});
		order.clear();

		row->label()->resetButton()->onClick();

		EXPECT_EQ(order, (Vector<String> { "unit" }));
		EXPECT_EQ(number->value(), 10.);
	}

	TEST_F(FieldRow, ResetSurvivesAListenerDroppingTheRow) {
		buildUnitRow();
		number->setValue(11.);
		unit->setValue(1u);
		// As the dispatch of a click does, the button outlives its own call
		const auto button = row->label()->resetButton();
		const auto weak = wptr<uikit::FieldRow> { row };
		::hg::discard = unit->onInputChange([this](ref<const InputChangeEvent>) {
			host->removeChild(row);
			row.reset();
			return EventResponse::eConsumed;
		});

		button->onClick();

		EXPECT_TRUE(weak.expired());
		EXPECT_EQ(order, (Vector<String> { "unit", "number" }));
		EXPECT_EQ(number->value(), 10.);
	}

	TEST_F(FieldRow, ResetSkipsReadOnlyInputs) {
		buildUnitRow();
		number->setValue(11.);
		unit->setValue(1u);
		unit->setReadOnly(true);
		hover(*number);
		row->label()->tick();
		EXPECT_TRUE(row->label()->resetButton()->isEnabled());

		row->label()->resetButton()->onClick();
		EXPECT_EQ(order, (Vector<String> { "number" }));
		EXPECT_EQ(unit->value(), 1u);

		// Still changed, but nothing left to reset
		row->label()->tick();
		EXPECT_TRUE(showsDot(*row));
		EXPECT_FALSE(row->label()->resetButton()->isEnabled());
	}

	TEST_F(FieldRow, FirstMessageIsShown) {
		const auto make = [] {
			return make_sptr<MessageSource>(
				make_sptr<uikit::Stack>(),
				make_sptr<uikit::Text>(),
				make_sptr<uikit::Text>()
			);
		};
		const auto first = make();
		const auto second = make();
		const auto own = uikit::makeFieldRow("Label", Vector<SharedPtr<InputBase>> { first, second }, nullptr);
		EXPECT_EQ(own->controlColumn()->children()->front(), first);

		second->note("second");
		own->tick();
		EXPECT_EQ(own->messageText()->getText(), "second");

		first->note("first");
		EXPECT_TRUE(own->shouldTick());
		own->tick();
		EXPECT_EQ(own->messageText()->getText(), "first");

		first->note({});
		second->note({});
		own->tick();
		EXPECT_EQ(own->controlColumn()->children()->size(), 1uz);
	}

	TEST_F(FieldRow, LabelClickGoesToTheFirstInput) {
		const auto make = [] {
			return make_sptr<ClickCounter>(
				make_sptr<uikit::Stack>(),
				make_sptr<uikit::Text>(),
				make_sptr<uikit::Text>()
			);
		};
		const auto first = make();
		const auto second = make();
		row = uikit::makeFieldRow("Label", Vector<SharedPtr<InputBase>> { first, second }, nullptr);
		host->addChild(row);
		size(row->label()->labelText(), 20.F);
		tick(window);

		click(*row->label()->labelText());

		EXPECT_EQ(first->clicks, 1u);
		EXPECT_EQ(second->clicks, 0u);
	}

	TEST_F(FieldRow, HighlightFindsNameAndValue) {
		const auto first = uikit::makeInputText();
		first->setValue("Steel Plate");
		const auto second = uikit::makeInputText();
		second->setValue("Old Steel");
		row = uikit::makeFieldRow("Steel name", Vector<SharedPtr<InputBase>> { first, second }, nullptr);
		// A field shows its value from its first tick on
		const auto both = make_sptr<uikit::HorizontalLayout>();
		both->addChild(first);
		both->addChild(second);
		host->addChild(row);
		host->addChild(both);
		tick(window);

		const auto name = row->label()->labelText();

		EXPECT_TRUE(row->highlight("name"));
		EXPECT_EQ(name->highlighted(), "name");

		EXPECT_TRUE(row->highlight("plate"));
		EXPECT_EQ(first->valueText()->highlighted(), "plate");

		EXPECT_TRUE(row->highlight("old"));
		EXPECT_EQ(second->valueText()->highlighted(), "old");

		EXPECT_TRUE(row->highlight("steel"));
		EXPECT_EQ(name->highlighted(), "steel");
		EXPECT_EQ(first->valueText()->highlighted(), "steel");
		EXPECT_EQ(second->valueText()->highlighted(), "steel");

		EXPECT_FALSE(row->highlight("wood"));
		EXPECT_FALSE(row->highlight(""));
		EXPECT_TRUE(name->highlighted().empty());
		EXPECT_TRUE(first->valueText()->highlighted().empty());
		EXPECT_TRUE(second->valueText()->highlighted().empty());
	}

	TEST_F(FieldRow, NameWithoutInputsIsFound) {
		row = uikit::makeFieldRow("Source", Vector<SharedPtr<InputBase>> {}, make_sptr<uikit::Stack>());
		const auto name = textIn(row, "Source");
		ASSERT_NE(name, nullptr);

		EXPECT_TRUE(row->highlight("sour"));
		EXPECT_EQ(name->highlighted(), "sour");
		EXPECT_FALSE(row->highlight("wood"));
	}

	TEST_F(FieldRow, MessageIsNoHit) {
		commit("9");
		const auto message = String { row->messageText()->getText() };
		ASSERT_FALSE(message.empty());
		ASSERT_TRUE(row->highlight("lab"));

		EXPECT_FALSE(row->highlight(message));
		EXPECT_TRUE(row->messageText()->highlighted().empty());
	}

	TEST_F(FieldRow, CheckboxMatchesByName) {
		const auto checkbox = uikit::makeInputCheckbox(uikit::CheckboxStyle::eLamp, "Cast shadows");
		checkbox->setValue(true);
		row = uikit::makeFieldRow("Visible", checkbox);

		EXPECT_TRUE(row->highlight("vis"));
		// The label of the checkbox is no value
		EXPECT_FALSE(row->highlight("cast"));
	}

	TEST_F(FieldRow, FocusInsideIsInUse) {
		const auto outside = uikit::makeInputFloat();
		host->addChild(outside);
		tick(window);
		EXPECT_FALSE(row->isInUse());

		router.focus(window, input);
		EXPECT_TRUE(row->isInUse());

		router.focus(window, outside);
		EXPECT_FALSE(row->isInUse());

		// An open edit keeps the row in use without the focus
		input->setEditText("3");
		ASSERT_TRUE(input->isInUse());
		EXPECT_TRUE(row->isInUse());
	}
}
