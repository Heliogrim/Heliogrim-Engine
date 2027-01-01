#include "pch.h"

/**/

#include <Engine.Common/String/Utf8String.hpp>
#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Atom/Text.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/HorizontalLayout.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/VerticalLayout.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>
#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/DropdownField.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/DropdownList.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/FieldRow.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/InputDropdown.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/InputFloat.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/UnitField.hpp>

#include "RouterFixture.hpp"
#include "TestWindowManager.hpp"

import Engine.Assets.Type;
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
	namespace dropdownKeys = ::hg::engine::input::key;

	constexpr auto brightText = engine::color { 0.7F, 0.6F, 0.5F, 1.F };
	constexpr auto dimText = engine::color { 0.1F, 0.2F, 0.3F, 1.F };

	class InputDropdown :
		public RouterFixture {
	protected:
		sptr<uikit::InputDropdown> dropdown;
		u32 changes = 0u;

	public:
		struct UnitParts {
			sptr<uikit::Surface> frame;
			sptr<Widget> number;
			sptr<Widget> line;
			sptr<Widget> unit;
			sptr<Widget> fill;
		};

	public:
		[[nodiscard]] static sptr<Widget> childOf(ref<const sptr<Widget>> widget_, const size_t idx_) {
			return (*widget_->children())[idx_];
		}

		[[nodiscard]] static UnitParts unitParts(ref<const sptr<Widget>> field_) {
			const auto row = childOf(field_, 1uz);
			const auto unit = childOf(row, 2uz);
			return UnitParts {
				.frame = Cast<uikit::Surface>(childOf(field_, 0uz)),
				.number = childOf(row, 0uz),
				.line = childOf(row, 1uz),
				.unit = unit,
				.fill = childOf(childOf(unit, 0uz), 0uz)
			};
		}

		[[nodiscard]] static string componentOf(ref<const sptr<uikit::Stack>> content_) {
			return Cast<uikit::Surface>(childOf(content_, 0uz))->component;
		}

		[[nodiscard]] static bool has(ref<const sptr<Widget>> widget_, const InteractiveStateFlagBits state_) {
			return static_cast<bool>(widget_->styleStates() & state_);
		}

		// The unit field in a field row, under a theme which only sizes its parts
		[[nodiscard]] sptr<Widget> mountUnitField(ref<const sptr<uikit::InputFloat>> number_) {
			// Leave the window first, replacing the content later would clear the new parent
			mount(make_sptr<uikit::Stack>());
			const auto field = uikit::makeUnitField(number_, dropdown);
			mountThemed(uikit::makeFieldRow("Intensity"sv, number_, field), unitTheme());
			return field;
		}

		// Ring room, part sizes and dimmed value text, as far as the tests look
		[[nodiscard]] static theming::Theme unitTheme() {
			const auto px = [](const f32 value_) { return ReflowUnit { ReflowUnitType::eAbsolute, value_ }; };
			const auto fixedWidth = [&px](const f32 width_) {
				auto style = theming::ComponentStyle {};
				style.box.with<attr::BoxLayout::minWidth>(px(width_));
				style.box.with<attr::BoxLayout::maxWidth>(px(width_));
				return style;
			};

			auto host = theming::ComponentStyle {};
			host.box.with<attr::BoxLayout::padding>(Padding { 3.F });
			host.box.with<attr::BoxLayout::minHeight>(px(34.F));
			host.box.with<attr::BoxLayout::widthGrow>(1.F);

			auto part = theming::ComponentStyle {};
			part.box.with<attr::BoxLayout::padding>(Padding { 0.F });
			part.box.with<attr::BoxLayout::minHeight>(px(28.F));
			part.box.with<attr::BoxLayout::widthGrow>(1.F);

			auto line = fixedWidth(1.F);
			line.box.with<attr::BoxLayout::minHeight>(px(26.F));

			auto value = theming::ComponentStyle {};
			value.text.with<attr::TextStyle::color>(brightText);
			auto disabled = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eDisable } };
			disabled.text.with<attr::TextStyle::color>(dimText);
			value.states.emplace_back(::hg::move(disabled));

			auto theme = theming::Theme {};
			theme.addComponentStyle(uikit::UikitComponentNames::fieldHost, ::hg::move(host));
			theme.addComponentStyle(uikit::UikitComponentNames::unitFieldPart, ::hg::move(part));
			theme.addComponentStyle(uikit::UikitComponentNames::unitFieldUnit, fixedWidth(77.F));
			theme.addComponentStyle(uikit::UikitComponentNames::unitFieldLine, ::hg::move(line));
			theme.addComponentStyle(uikit::UikitComponentNames::fieldText, ::hg::move(value));
			return theme;
		}

		// The background of the open list, which takes the size of the list
		[[nodiscard]] sptr<uikit::Surface> listSurface() const {
			for (const auto& layer : window->layers()) {
				if (auto hit = surfaceIn(static_cast<sptr<Widget>>(layer->host.lock()), uikit::UikitComponentNames::dropdownList)) {
					return hit;
				}
			}
			return nullptr;
		}

		[[nodiscard]] static sptr<uikit::Surface> surfaceIn(ref<const sptr<Widget>> from_, const StringView component_) {
			if (const auto surface = Cast<uikit::Surface>(from_); surface != nullptr && surface->component == component_) {
				return surface;
			}

			if (const auto children = from_->children(); children != nullptr) {
				for (const auto& child : *children) {
					if (auto hit = surfaceIn(child, component_)) {
						return hit;
					}
				}
			}

			return nullptr;
		}

		// A list row is a stack over its own surface
		static void rowsIn(ref<const sptr<Widget>> from_, ref<Vector<sptr<Widget>>> out_) {
			const auto children = from_->children();
			if (children == nullptr || children->empty()) {
				return;
			}

			const auto look = Cast<uikit::Surface>(children->front());
			if (look != nullptr && look->component == uikit::UikitComponentNames::dropdownRow) {
				out_.push_back(from_);
			}

			for (const auto& child : *children) {
				rowsIn(child, out_);
			}
		}

		void SetUp() override {
			RouterFixture::SetUp();
			router.unregisterWindow(window.get());

			// The dropdown opens its list on the manager's router, so the window has to be registered there
			TestWindowManager::install(window);

			dropdown = uikit::makeInputDropdown(Vector<String> { "lux", "lumen", "candela" });
			show(dropdown);
		}

		void TearDown() override {
			TestWindowManager::uninstall(window);
			RouterFixture::TearDown();
		}

		void show(ref<const sptr<uikit::InputDropdown>> input_) {
			mount(input_);
			input_->onInputChange(
				[this](ref<const InputChangeEvent>) {
					++changes;
					return EventResponse::eHandled;
				}
			);
		}

		void focusDropdown() {
			WindowManager::get()->focus(window, dropdown);
		}

		void press(const u32 key_, const u16 modifier_ = 0u) {
			::hg::discard = WindowManager::get()->route(
				window,
				engine::input::event::KeyboardEvent { key_, true, modifier_ }
			);
			tick(window);
		}

		void type(const StringView text_) {
			::hg::discard = WindowManager::get()->route(
				window,
				engine::input::event::TextInputEvent { String { text_ }, false }
			);
		}

		void click(const s32 x_, const s32 y_, const u32 button_ = ::hg::engine::input::mouse::left) {
			::hg::discard = WindowManager::get()->route(
				window,
				engine::input::event::MouseButtonEvent { math::ivec2 { x_, y_ }, button_, true, 0u }
			);
			::hg::discard = WindowManager::get()->route(
				window,
				engine::input::event::MouseButtonEvent { math::ivec2 { x_, y_ }, button_, false, 0u }
			);
			tick(window);
		}

		[[nodiscard]] bool isOpen() const {
			return WindowManager::get()->hasOpenPopup(window.get());
		}

		[[nodiscard]] string shown() const {
			return string { dropdown->getContent()->valueText()->getText() };
		}

		[[nodiscard]] static sptr<uikit::Text> textIn(ref<const sptr<Widget>> from_, const StringView text_) {
			if (const auto text = Cast<uikit::Text>(from_); text != nullptr && text->getText() == text_) {
				return text;
			}

			if (const auto children = from_->children(); children != nullptr) {
				for (const auto& child : *children) {
					if (auto hit = textIn(child, text_)) {
						return hit;
					}
				}
			}

			return nullptr;
		}

		// Replaces the mounted content by the widget under a provider with just this theme
		void mountThemed(ref<const sptr<Widget>> child_, theming::Theme theme_) {
			// Leave the window first, replacing the content later would clear the new parent
			mount(make_sptr<uikit::Stack>());

			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(::hg::move(theme_));

			const auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(child_);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);
			mount(provider);
		}

		[[nodiscard]] sptr<Widget> rowOf(const StringView label_) const {
			for (const auto& layer : window->layers()) {
				if (const auto text = textIn(static_cast<sptr<Widget>>(layer->host.lock()), label_)) {
					return text->parent();
				}
			}
			return nullptr;
		}

		// Without a theme the rows have no height of their own
		void sizeRows() {
			for (const auto label : { "lux"sv, "lumen"sv, "candela"sv }) {
				size(std::static_pointer_cast<uikit::Stack>(rowOf(label)), 20.F);
			}
			tick(window);
		}

		EventReply buttonAt(
			ref<const sptr<Widget>> target_,
			const bool down_,
			const u32 button_ = ::hg::engine::input::mouse::left
		) {
			const auto& state = target_->getLayoutState();
			const auto reply = WindowManager::get()->route(
				window,
				engine::input::event::MouseButtonEvent {
					math::ivec2 {
						static_cast<s32>(state.layoutOffset.x) + 5, static_cast<s32>(state.layoutOffset.y) + 5
					},
					button_, down_, 0u
				}
			);
			tick(window);
			return reply;
		}

		void hover(ref<const sptr<Widget>> target_) {
			const auto& state = target_->getLayoutState();
			moveTo(state.layoutOffset.x + 5.F, state.layoutOffset.y + 5.F);
		}

		void moveTo(const f32 x_, const f32 y_) {
			::hg::discard = WindowManager::get()->route(
				window,
				engine::input::event::MouseMoveEvent { math::fvec2 { x_, y_ }, math::fvec2 { 0.F }, 0u, 0u }
			);
		}

		[[nodiscard]] u32 selectedRows() const {
			auto count = 0u;
			for (const auto label : { "lux"sv, "lumen"sv, "candela"sv }) {
				const auto states = rowOf(label)->styleStates();
				count += static_cast<bool>(states & InteractiveStateFlagBits::eSelected) ? 1u : 0u;
			}
			return count;
		}

		void expectBoundChangeCloses() {
		Opt<u32> polled = SomeVal<u32>(0u);
		bindSlot<attr::InputData::value>(*dropdown, poll<u32>([&polled] { return std::as_const(polled); }));
		runBindings();
		focusDropdown();
		press(dropdownKeys::enter);
		ASSERT_TRUE(isOpen());

		polled = SomeVal<u32>(2u);
		runBindings();

		EXPECT_FALSE(isOpen());
		EXPECT_EQ(dropdown->value(), 2u);
		EXPECT_EQ(changes, 0u);
		}
	};

	TEST_F(InputDropdown, KeysOpenMovePick) {
		focusDropdown();

		press(dropdownKeys::enter);
		press(dropdownKeys::down);
		press(dropdownKeys::down);
		EXPECT_TRUE(isOpen());
		EXPECT_EQ(changes, 0u);

		press(dropdownKeys::enter);

		EXPECT_FALSE(isOpen());
		EXPECT_EQ(dropdown->value(), 2u);
		EXPECT_EQ(shown(), "candela");
		EXPECT_EQ(changes, 1u);
	}

	TEST_F(InputDropdown, TheUiFontLoadsTheCaretAndTheSubmenuArrow) {
		const auto caret = dropdown->getContent()->caretText()->getText();

		for (const auto sign : std::array { StringView { caret }, "\u203A"sv }) {
			auto offset = String::size_type { 0u };
			const auto code = decodeUtf8(sign, offset);

			EXPECT_TRUE(
				std::ranges::any_of(
					uiFontRanges,
					[code](ref<const GlyphRange> range_) { return code >= range_.begin && code < range_.end; }
				)
			) << static_cast<u32>(code);
		}
	}

	TEST_F(InputDropdown, SpaceAndAltDownOpen) {
		focusDropdown();

		press(dropdownKeys::space, static_cast<u16>(::hg::engine::input::mod::ctrl));
		EXPECT_FALSE(isOpen());
		press(dropdownKeys::enter, static_cast<u16>(::hg::engine::input::mod::alt));
		EXPECT_FALSE(isOpen());

		press(dropdownKeys::space);
		EXPECT_TRUE(isOpen());
		press(0x1Bu);

		press(dropdownKeys::down);
		EXPECT_FALSE(isOpen());
		press(dropdownKeys::down, static_cast<u16>(::hg::engine::input::mod::alt));
		EXPECT_TRUE(isOpen());
	}

	TEST_F(InputDropdown, TypingJumpsToMatch) {
		focusDropdown();
		press(dropdownKeys::enter);

		type("L"sv);
		type("u"sv);
		type("M"sv);
		type("z"sv);
		press(dropdownKeys::enter);

		EXPECT_EQ(dropdown->value(), 1u);
		EXPECT_EQ(changes, 1u);
	}

	TEST_F(InputDropdown, EscapeKeepsValue) {
		focusDropdown();
		press(dropdownKeys::enter);
		press(dropdownKeys::down);

		press(0x1Bu);

		EXPECT_FALSE(isOpen());
		EXPECT_EQ(dropdown->value(), 0u);
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputDropdown, FocusReturns) {
		focusDropdown();
		press(dropdownKeys::enter);
		EXPECT_FALSE(dropdown->state().isFocus());

		press(dropdownKeys::down);
		press(dropdownKeys::enter);

		EXPECT_TRUE(dropdown->state().isFocus());
	}

	TEST_F(InputDropdown, MissingValueClosesList) {
		focusDropdown();
		press(dropdownKeys::enter);
		EXPECT_TRUE(isOpen());

		dropdown->onBindingMissing(attr::InputData::value, true);
		tick(window);
		press(dropdownKeys::enter);

		EXPECT_FALSE(isOpen());
		EXPECT_EQ(shown(), "");
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputDropdown, SettleClosesWithoutChange) {
		const auto closers = std::array<std::function<void()>, 5> {
			[this] { dropdown->settleEdit(); },
			[this] { dropdown->setValue(1u); },
			[this] { dropdown->setMixed(true); },
			[this] { dropdown->setReadOnly(true); },
			[this] { dropdown->disable(); }
		};

		for (const auto& close : closers) {
			dropdown->setReadOnly(false);
			focusDropdown();
			press(dropdownKeys::enter);
			EXPECT_TRUE(isOpen());

			close();

			EXPECT_FALSE(isOpen());
			EXPECT_EQ(changes, 0u);
		}
	}

	TEST_F(InputDropdown, NoLabelsDoesNotOpen) {
		dropdown = uikit::makeInputDropdown(Vector<String> {});
		show(dropdown);
		focusDropdown();

		press(dropdownKeys::enter);

		EXPECT_FALSE(isOpen());
		EXPECT_EQ(shown(), "");

		dropdown = uikit::makeInputDropdown(Vector<String> { "lux" });
		show(dropdown);
		focusDropdown();
		press(dropdownKeys::enter);

		EXPECT_TRUE(isOpen());
	}

	TEST_F(InputDropdown, PastTheEndShowsNothing) {
		dropdown->setValue(1u);
		ASSERT_EQ(shown(), "lumen");

		dropdown->setValue(7u);
		focusDropdown();
		press(dropdownKeys::enter);

		EXPECT_EQ(shown(), "");
		ASSERT_TRUE(isOpen());
		EXPECT_EQ(selectedRows(), 0u);
	}

	TEST_F(InputDropdown, NewLabelsKeepTheIndexAndCloseTheList) {
		focusDropdown();
		const auto index = dropdown->value();
		press(dropdownKeys::enter);
		ASSERT_TRUE(isOpen());

		auto labels = Vector<String> { "First", "Second", "Third", "Fourth" };
		const auto expected = labels[index];
		dropdown->setLabels(labels);
		EXPECT_FALSE(isOpen());
		EXPECT_EQ(dropdown->value(), index);
		EXPECT_EQ(shown(), expected);
		EXPECT_EQ(changes, 0u);

		press(dropdownKeys::enter);
		dropdown->setLabels(labels);
		EXPECT_TRUE(isOpen());
	}

	TEST_F(InputDropdown, PickSendsOneCommit) {
		size(dropdown->getContent(), 200.F);
		tick(window);
		click(10, 10);
		ASSERT_TRUE(isOpen());

		const auto row = rowOf("candela"sv);
		ASSERT_NE(row, nullptr);
		size(std::static_pointer_cast<uikit::Stack>(row), 20.F);
		tick(window);
		const auto& state = row->getLayoutState();
		click(static_cast<s32>(state.layoutOffset.x) + 5, static_cast<s32>(state.layoutOffset.y) + 5);

		EXPECT_FALSE(isOpen());
		EXPECT_EQ(dropdown->value(), 2u);
		EXPECT_EQ(changes, 1u);
		EXPECT_TRUE(dropdown->state().isFocus());
	}

	TEST_F(InputDropdown, PickingTheCurrentEntryOnlyEndsAMixedState) {
		focusDropdown();
		press(dropdownKeys::enter);
		press(dropdownKeys::enter);
		EXPECT_EQ(changes, 0u);

		dropdown->setMixed(true);
		EXPECT_EQ(shown(), "mixed");
		press(dropdownKeys::enter);
		press(dropdownKeys::down);
		press(dropdownKeys::enter);

		EXPECT_FALSE(dropdown->isMixed());
		EXPECT_EQ(dropdown->value(), 0u);
		EXPECT_EQ(changes, 1u);
	}

	TEST_F(InputDropdown, UnitFieldChangesOnlyTheUnitAndGivesTheNumberTheRest) {
		const auto number = uikit::makeInputFloat();
		number->setValue(1200.0);
		const auto field = mountUnitField(number);
		auto numberChanges = 0u;
		number->onInputChange(
			[&numberChanges](ref<const InputChangeEvent>) {
				++numberChanges;
				return EventResponse::eHandled;
			}
		);
		focusDropdown();

		press(dropdownKeys::enter);
		press(dropdownKeys::down);
		press(dropdownKeys::enter);

		EXPECT_EQ(dropdown->value(), 1u);
		EXPECT_EQ(numberChanges, 0u);
		EXPECT_DOUBLE_EQ(number->value(), 1200.0);

		const auto parts = unitParts(field);
		const auto& whole = field->getLayoutState();
		const auto& left = parts.number->getLayoutState();
		const auto& line = parts.line->getLayoutState();
		const auto& right = parts.unit->getLayoutState();
		ASSERT_GT(whole.layoutSize.x, 78.F);
		EXPECT_FLOAT_EQ(line.layoutSize.x, 1.F);
		EXPECT_FLOAT_EQ(right.layoutSize.x, 77.F);
		EXPECT_FLOAT_EQ(line.layoutOffset.x, left.layoutOffset.x + left.layoutSize.x);
		EXPECT_FLOAT_EQ(right.layoutOffset.x, line.layoutOffset.x + line.layoutSize.x);
		EXPECT_FLOAT_EQ(left.layoutSize.x, whole.layoutSize.x - 6.F - 78.F);
	}

	TEST_F(InputDropdown, UnitFieldDrawsOneSurfaceForBothInputs) {
		const auto number = uikit::makeInputFloat();
		const auto field = mountUnitField(number);

		const auto parts = unitParts(field);

		EXPECT_EQ(parts.frame->component, uikit::UikitComponentNames::field);
		EXPECT_EQ(componentOf(number->getContent()), uikit::UikitComponentNames::unitFieldWell);
		EXPECT_EQ(componentOf(dropdown->getContent()), uikit::UikitComponentNames::unitFieldWell);
	}

	TEST_F(InputDropdown, UnitFieldShowsHoverAndFocusOfEitherInput) {
		using enum InteractiveStateFlagBits;
		const auto number = uikit::makeInputFloat();
		const auto parts = unitParts(mountUnitField(number));

		hover(number);
		EXPECT_TRUE(has(parts.frame, eHover));
		hover(dropdown);
		EXPECT_TRUE(has(parts.frame, eHover));
		moveTo(310.F, 230.F);
		EXPECT_FALSE(has(parts.frame, eHover));

		WindowManager::get()->focus(window, number);
		EXPECT_TRUE(has(parts.frame, eFocus));
		EXPECT_FALSE(has(parts.fill, eFocus));

		focusDropdown();
		EXPECT_TRUE(has(parts.frame, eFocus));
		EXPECT_TRUE(has(parts.fill, eFocus));

		WindowManager::get()->blur(window);
		EXPECT_FALSE(has(parts.frame, eFocus));
		EXPECT_FALSE(has(parts.fill, eFocus));
	}

	TEST_F(InputDropdown, UnitFieldKeepsHoverOnTheLine) {
		using enum InteractiveStateFlagBits;
		const auto number = uikit::makeInputFloat();
		const auto parts = unitParts(mountUnitField(number));
		const auto& line = parts.line->getLayoutState();
		hover(number);

		moveTo(line.layoutOffset.x + 0.5F, line.layoutOffset.y + 5.F);

		ASSERT_FALSE(has(number, eHover));
		ASSERT_FALSE(has(dropdown, eHover));
		EXPECT_TRUE(has(parts.frame, eHover));
	}

	TEST_F(InputDropdown, UnitFieldShowsTheStatusOfTheNumber) {
		using enum InteractiveStateFlagBits;
		const auto number = uikit::makeInputFloat();
		number->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1.5 });
		number->setValue(1.);
		const auto parts = unitParts(mountUnitField(number));
		WindowManager::get()->focus(window, number);

		press(dropdownKeys::up, static_cast<u16>(::hg::engine::input::mod::ctrl));
		EXPECT_TRUE(has(parts.frame, eWarning));

		type("-");
		press(dropdownKeys::enter);
		EXPECT_TRUE(has(parts.frame, eInvalid));
		EXPECT_FALSE(has(parts.frame, eWarning));
	}

	TEST_F(InputDropdown, UnitFieldLooksLockedOnlyWhenBothInputsAre) {
		using enum InteractiveStateFlagBits;
		const auto number = uikit::makeInputFloat();
		number->setReadOnly(true);
		const auto parts = unitParts(mountUnitField(number));
		EXPECT_FALSE(has(parts.frame, eDisable));

		dropdown->disable();
		EXPECT_TRUE(has(parts.frame, eDisable));
		EXPECT_TRUE(has(parts.line, eDisable));

		number->setReadOnly(false);
		EXPECT_FALSE(has(parts.frame, eDisable));
		EXPECT_FALSE(has(parts.line, eDisable));
		EXPECT_FALSE(has(number, eDisable));
		EXPECT_EQ(dropdown->getContent()->valueText()->get<attr::TextStyle::color>(), dimText);
	}

	TEST_F(InputDropdown, UnitFieldMayGoBeforeItsInputs) {
		using enum InteractiveStateFlagBits;
		const auto number = uikit::makeInputFloat();
		auto frame = wptr<Widget> {};
		{
			const auto field = uikit::makeUnitField(number, dropdown);
			mount(field);
			frame = field;
		}

		mount(make_sptr<uikit::Stack>());
		ASSERT_TRUE(frame.expired());
		// Frees the frame itself, so a hook its destructor left behind points into released memory
		frame.reset();
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(dropdown);
		mount(column);
		// A left state follower gets called here, a use after free that need not always crash
		number->setStyleState(eFocus, true);
		focusDropdown();

		press(dropdownKeys::enter);

		const auto list = listSurface();
		ASSERT_NE(list, nullptr);
		const auto& box = dropdown->getLayoutState();
		const auto& shownAt = list->getLayoutState();
		EXPECT_FLOAT_EQ(shownAt.layoutOffset.x, box.layoutOffset.x);
		EXPECT_FLOAT_EQ(shownAt.layoutSize.x, box.layoutSize.x);
		EXPECT_FLOAT_EQ(shownAt.layoutOffset.y, box.layoutOffset.y + box.layoutSize.y);
	}

	TEST_F(InputDropdown, ListOfADropdownAloneLinesUpWithItsWell) {
		mount(make_sptr<uikit::Stack>());
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(dropdown);
		mountThemed(column, unitTheme());
		const auto surface = childOf(dropdown->getContent(), 0uz);
		const auto& field = surface->getLayoutState();
		focusDropdown();

		press(dropdownKeys::enter);

		const auto list = listSurface();
		ASSERT_NE(list, nullptr);
		const auto& shownAt = list->getLayoutState();
		EXPECT_FLOAT_EQ(shownAt.layoutOffset.x, field.layoutOffset.x);
		EXPECT_FLOAT_EQ(shownAt.layoutSize.x, field.layoutSize.x);
		EXPECT_FLOAT_EQ(shownAt.layoutOffset.y, field.layoutOffset.y + field.layoutSize.y);
	}

	TEST_F(InputDropdown, ListInAUnitFieldTakesTheUnitPart) {
		const auto number = uikit::makeInputFloat();
		const auto parts = unitParts(mountUnitField(number));
		const auto& line = parts.line->getLayoutState();
		const auto& field = parts.frame->getLayoutState();
		focusDropdown();

		press(dropdownKeys::enter);

		const auto list = listSurface();
		ASSERT_NE(list, nullptr);
		const auto& shownAt = list->getLayoutState();
		EXPECT_FLOAT_EQ(shownAt.layoutOffset.x, line.layoutOffset.x);
		EXPECT_FLOAT_EQ(shownAt.layoutSize.x, 78.F);
		EXPECT_FLOAT_EQ(shownAt.layoutOffset.y, field.layoutOffset.y + field.layoutSize.y + 3.F);

		auto rows = Vector<sptr<Widget>> {};
		for (const auto& layer : window->layers()) {
			rowsIn(static_cast<sptr<Widget>>(layer->host.lock()), rows);
		}
		ASSERT_EQ(rows.size(), 3uz);
		for (const auto& row : rows) {
			// The theme does not reach the popup, so the padding is taken from where the row starts
			const auto padding = row->getLayoutState().layoutOffset.x - shownAt.layoutOffset.x;
			EXPECT_NEAR(row->getLayoutState().layoutSize.x, shownAt.layoutSize.x - 2.F * padding, 0.01F);
		}
	}

	TEST_F(InputDropdown, CaretFollowsTheFieldStates) {
		constexpr auto bright = engine::color { 0.7F, 0.6F, 0.5F, 1.F };
		constexpr auto dim = engine::color { 0.1F, 0.2F, 0.3F, 1.F };
		auto style = theming::ComponentStyle {};
		style.text.with<attr::TextStyle::color>(bright);
		auto disabled = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eDisable } };
		disabled.text.with<attr::TextStyle::color>(dim);
		style.states.emplace_back(::hg::move(disabled));
		auto theme = theming::Theme {};
		theme.addComponentStyle(uikit::UikitComponentNames::dropdownCaret, ::hg::move(style));
		mountThemed(dropdown, ::hg::move(theme));
		const auto caret = textIn(dropdown, "▾"sv);
		ASSERT_NE(caret, nullptr);
		ASSERT_EQ(caret->get<attr::TextStyle::color>(), bright);

		dropdown->disable();
		EXPECT_EQ(caret->get<attr::TextStyle::color>(), dim);

		caret->cascadeContextChange(false);
		dropdown->enable();
		EXPECT_EQ(caret->get<attr::TextStyle::color>(), bright);
	}

	TEST_F(InputDropdown, OneRowIsHighlightedAfterPointerAndKeys) {
		focusDropdown();
		press(dropdownKeys::enter);
		sizeRows();

		hover(rowOf("lumen"sv));
		press(dropdownKeys::down);
		EXPECT_EQ(selectedRows(), 1u);

		hover(rowOf("lux"sv));
		hover(rowOf("candela"sv));
		EXPECT_EQ(selectedRows(), 1u);
	}

	TEST_F(InputDropdown, TheReleasePicks) {
		focusDropdown();
		press(dropdownKeys::enter);
		sizeRows();
		const auto row = rowOf("candela"sv);

		buttonAt(row, true);
		EXPECT_TRUE(isOpen());
		EXPECT_EQ(changes, 0u);

		buttonAt(row, false);
		EXPECT_FALSE(isOpen());
		EXPECT_EQ(dropdown->value(), 2u);
		EXPECT_EQ(changes, 1u);
	}

	TEST_F(InputDropdown, ReleaseOnAnotherRowPicksNothing) {
		focusDropdown();
		press(dropdownKeys::enter);
		sizeRows();

		buttonAt(rowOf("lumen"sv), true);
		buttonAt(rowOf("candela"sv), false);

		EXPECT_TRUE(isOpen());
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputDropdown, ReleaseWithoutAPressPicksNothing) {
		focusDropdown();
		press(dropdownKeys::enter);
		sizeRows();

		buttonAt(rowOf("candela"sv), false);

		EXPECT_TRUE(isOpen());
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputDropdown, PickAboveAButtonDoesNotClickIt) {
		auto clicks = 0u;
		const auto button = make_sptr<uikit::ActionButton>();
		button->onClick = [&clicks] { ++clicks; };
		size(button, 100.F);
		size(dropdown->getContent(), 20.F);
		const auto column = make_sptr<uikit::VerticalLayout>();
		mount(make_sptr<uikit::Stack>());
		column->addChild(dropdown);
		column->addChild(button);
		mount(column);
		focusDropdown();
		press(dropdownKeys::enter);
		sizeRows();
		const auto row = rowOf("lumen"sv);
		ASSERT_GE(row->getLayoutState().layoutOffset.y, button->getLayoutState().layoutOffset.y);

		buttonAt(row, true);
		buttonAt(row, false);

		EXPECT_EQ(changes, 1u);
		EXPECT_EQ(clicks, 0u);
	}

	TEST_F(InputDropdown, ClickOnTheOpenFieldOrOutsideClosesWithoutCommit) {
		size(dropdown->getContent(), 20.F);
		tick(window);

		click(5, 5);
		ASSERT_TRUE(isOpen());
		click(5, 5);
		EXPECT_FALSE(isOpen());

		click(5, 5);
		ASSERT_TRUE(isOpen());
		click(300, 230);
		EXPECT_FALSE(isOpen());
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputDropdown, EscapeGivesTheFocusBack) {
		focusDropdown();
		press(dropdownKeys::enter);
		ASSERT_FALSE(dropdown->state().isFocus());

		press(0x1Bu);

		EXPECT_TRUE(dropdown->state().isFocus());
	}

	TEST_F(InputDropdown, UpMovesAndStopsAtTheFirstRow) {
		dropdown->setValue(2u);
		focusDropdown();
		press(dropdownKeys::enter);

		press(dropdownKeys::up);
		EXPECT_TRUE(static_cast<bool>(rowOf("lumen"sv)->styleStates() & InteractiveStateFlagBits::eSelected));
		press(dropdownKeys::up);
		press(dropdownKeys::up);
		press(dropdownKeys::enter);

		EXPECT_EQ(dropdown->value(), 0u);
		EXPECT_EQ(changes, 1u);
	}

	TEST_F(InputDropdown, ListIsAtLeastAsWideAsTheField) {
		size(dropdown->getContent(), 200.F);
		tick(window);
		focusDropdown();
		press(dropdownKeys::enter);

		auto widget = rowOf("lux"sv);
		while (widget != nullptr && Cast<uikit::DropdownList>(widget) == nullptr) {
			widget = widget->parent();
		}

		ASSERT_NE(widget, nullptr);
		EXPECT_GE(widget->getLayoutState().layoutSize.x, 200.F);
	}

	TEST_F(InputDropdown, DestroyedWhileOpenClosesList) {
		focusDropdown();
		press(dropdownKeys::enter);
		ASSERT_TRUE(isOpen());
		const auto observed = wptr<uikit::InputDropdown> { dropdown };

		mount(make_sptr<uikit::Stack>());
		dropdown.reset();
		tick(window);

		EXPECT_TRUE(observed.expired());
		EXPECT_FALSE(isOpen());
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputDropdown, BoundValueChangeClosesOpenList) {
		expectBoundChangeCloses();
	}

	TEST_F(InputDropdown, BoundValueChangeClosesOpenListInColumn) {
		// Leave the window first, replacing the content later would clear the new parent
		mount(make_sptr<uikit::Stack>());
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(dropdown);
		mount(column);
		size(dropdown->getContent(), 20.F);

		expectBoundChangeCloses();
	}

	TEST_F(InputDropdown, RightButtonNeitherOpensNorPicks) {
		constexpr auto rightButton = 3u;
		click(5, 5, rightButton);
		EXPECT_FALSE(isOpen());

		focusDropdown();
		press(dropdownKeys::enter);
		sizeRows();
		const auto row = rowOf("candela");
		EXPECT_FALSE(buttonAt(row, true, rightButton).isConsumed());
		buttonAt(row, false, rightButton);
		buttonAt(row, true);
		buttonAt(row, false, rightButton);

		EXPECT_TRUE(isOpen());
		EXPECT_EQ(dropdown->value(), 0u);
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputDropdown, KeysWithoutAHighlightedRow) {
		dropdown->setMixed(true);
		focusDropdown();
		press(dropdownKeys::enter);

		press(dropdownKeys::enter);
		::hg::discard = WindowManager::get()->route(
			window,
			engine::input::event::TextInputEvent { String { "l" }, true }
		);
		tick(window);
		EXPECT_TRUE(isOpen());
		EXPECT_EQ(selectedRows(), 0u);
		EXPECT_EQ(changes, 0u);

		press(dropdownKeys::up);
		press(dropdownKeys::enter);

		EXPECT_EQ(dropdown->value(), 2u);
		EXPECT_EQ(changes, 1u);
	}
}
