#include "pch.h"

/**/

#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>

#include "PanelTestKit.hpp"

import Editor.UI;
import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		[[nodiscard]] PaintStyleAttributes resolvedPaint(const StringView component_, const StyleStates states_) {
			auto surface = make_sptr<uikit::Surface>();
			surface->component = String { component_ };

			constexpr auto bits = std::array {
				InteractiveStateFlagBits::eSelected, InteractiveStateFlagBits::eHover,
				InteractiveStateFlagBits::eFocus, InteractiveStateFlagBits::ePress,
				InteractiveStateFlagBits::eInvalid, InteractiveStateFlagBits::eWarning, InteractiveStateFlagBits::eDisable
			};
			for (const auto bit : bits) {
				if (states_.unwrap & static_cast<u8>(bit)) {
					surface->setStyleState(bit, true);
				}
			}

			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(editor::ui::makeEditorTheme({}));

			auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(surface);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);

			return surface->getStyleAttributes();
		}

		[[nodiscard]] engine::color resolvedTint(const StringView component_, const StyleStates states_) {
			return resolvedPaint(component_, states_).valueOf<attr::PaintStyle::tint>();
		}

		// Disables and enables a shown slider, every surface of its track has to follow
		void expectTrackFollows(const auto slider_) {
			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(editor::ui::makeEditorTheme({}));

			auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(slider_);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);

			const auto disabledStates = StyleStates { InteractiveStateFlagBits::eDisable };
			for (const auto disabled : { true, false }) {
				slider_->setStyleState(InteractiveStateFlagBits::eDisable, disabled);

				auto surfaces = 0u;
				auto index = 0u;
				for (const auto& child : *slider_->track()->children()) {
					SCOPED_TRACE(::testing::Message() << "child " << index++ << (disabled ? " disabled" : " enabled"));
					const auto surface = Cast<uikit::Surface>(child);
					if (surface == nullptr) {
						continue;
					}

					++surfaces;
					const auto expected = resolvedTint(surface->component, disabled ? disabledStates : StyleStates {});
					EXPECT_EQ(surface->getStyleAttributes().template valueOf<attr::PaintStyle::tint>(), expected);
				}
				EXPECT_GE(surfaces, 2u);
			}
		}

		[[nodiscard]] auto resolvedText(const StringView component_, const StyleStates states_) {
			auto host = make_sptr<uikit::Surface>();
			for (const auto bit : {
					InteractiveStateFlagBits::eSelected,
					InteractiveStateFlagBits::eHover,
					InteractiveStateFlagBits::ePress,
					InteractiveStateFlagBits::eDisable
			}) {
				if (states_.unwrap & static_cast<u8>(bit)) {
					host->setStyleState(bit, true);
				}
			}

			auto label = make_sptr<uikit::Text>(ReflowClassList { component_ }, nullptr);
			label->stateHost = host;

			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(editor::ui::makeEditorTheme({}));

			auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(label);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);

			return label->getStyleAttributes();
		}

		[[nodiscard]] engine::color resolvedTextColor(const StringView component_, const StyleStates states_) {
			return resolvedText(component_, states_).valueOf<attr::TextStyle::color>();
		}

		struct ButtonExpectation {
			uikit::ButtonVariant variant;
			engine::color fill, border, hover, press, text, textHover;
		};

		struct Box {
			ReflowUnit minWidth, maxWidth, minHeight, maxHeight;
			Padding padding;
		};

		[[nodiscard]] Box boxOf(const StringView component_) {
			auto surface = make_sptr<uikit::Surface>();
			surface->component = String { component_ };
			Vector<theming::Theme> themes {};
			themes.emplace_back(editor::ui::makeEditorTheme({}));
			auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(surface);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);
			const auto& box = surface->getLayoutAttributes();
			return Box {
				box.valueOf<attr::BoxLayout::minWidth>(), box.valueOf<attr::BoxLayout::maxWidth>(),
				box.valueOf<attr::BoxLayout::minHeight>(), box.valueOf<attr::BoxLayout::maxHeight>(),
				box.valueOf<attr::BoxLayout::padding>()
			};
		}

		[[nodiscard]] std::pair<ReflowUnit, ReflowUnit> heightOf(const StringView component_) {
			const auto box = boxOf(component_);
			return { box.minHeight, box.maxHeight };
		}

		[[nodiscard]] StyleStates states(const std::initializer_list<InteractiveStateFlagBits> bits_) {
			auto result = StyleStates {};
			for (const auto bit : bits_) {
				result = result | StyleStates { bit };
			}

			return result;
		}

		void mountThemed(ref<const sptr<engine::reflow::Widget>> widget_) {
			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(editor::ui::makeEditorTheme({}));

			auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(widget_);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);
		}
	}

	TEST(EditorTheme, RowHeightsAreFixed) {
		const auto tree = heightOf(uikit::UikitComponentNames::treeRow);
		EXPECT_EQ(tree.first.type, ReflowUnitType::eAbsolute);
		EXPECT_FLOAT_EQ(tree.first.value, 28.F);
		EXPECT_FLOAT_EQ(tree.second.value, 28.F);
		const auto menu = heightOf(editor::ui::EditorUiComponentNames::menuItem);
		EXPECT_EQ(menu.first.type, ReflowUnitType::eAbsolute);
		EXPECT_FLOAT_EQ(menu.first.value, 26.F);
		EXPECT_FLOAT_EQ(menu.second.value, 26.F);
	}

	TEST(EditorTheme, TokensMatchBrandPalette) {
		const auto& t = editor::ui::editorTokens;
		EXPECT_EQ(t.coal.n0, (engine::color { 6.F, 6.F, 7.F, 255.F }));
		EXPECT_EQ(t.coal.n3, (engine::color { 21.F, 21.F, 24.F, 255.F }));
		EXPECT_EQ(t.coal.n12, (engine::color { 236.F, 236.F, 238.F, 255.F }));
		EXPECT_EQ(t.ember.v500, (engine::color { 255.F, 106.F, 31.F, 255.F }));
		EXPECT_EQ(t.frost.v800, (engine::color { 11.F, 53.F, 80.F, 255.F }));
		EXPECT_EQ(t.frost.v500, (engine::color { 92.F, 200.F, 255.F, 255.F }));
		EXPECT_EQ(t.semantic.danger, (engine::color { 240.F, 85.F, 90.F, 255.F }));
		EXPECT_EQ(t.axis.z, (engine::color { 74.F, 143.F, 240.F, 255.F }));
		EXPECT_FLOAT_EQ(editor::ui::withAlpha(t.coal.n0, 0.62F).w, 0.62F * 255.F);
		EXPECT_FLOAT_EQ(t.radius.modal, 12.F);
		EXPECT_FLOAT_EQ(t.type.base, 13.F);
	}

	TEST(EditorTheme, DialogCardResolvesThemeTint) {
		const auto p = resolvedPaint(uikit::UikitComponentNames::dialogCard, {});
		EXPECT_EQ(p.valueOf<attr::PaintStyle::tint>(), editor::ui::editorTokens.coal.n3);
		EXPECT_EQ(p.valueOf<attr::PaintStyle::borderColor>(), editor::ui::editorTokens.coal.n6);
		EXPECT_FLOAT_EQ(p.valueOf<attr::PaintStyle::borderWidth>(), 1.F);
		EXPECT_EQ(p.valueOf<attr::PaintStyle::borderRadius>(), math::fvec4 { 12.F });
	}

	TEST(EditorTheme, ScrimIsTranslucentCoal) {
		const auto p = resolvedPaint(uikit::UikitComponentNames::dialogScrim, {});
		EXPECT_EQ(p.valueOf<attr::PaintStyle::tint>(), editor::ui::withAlpha(editor::ui::editorTokens.coal.n0, 0.62F));
		EXPECT_FLOAT_EQ(p.valueOf<attr::PaintStyle::borderWidth>(), 0.F);
	}

	TEST(EditorTheme, ToastIconsTakeSeverityColour) {
		const auto& t = editor::ui::editorTokens;
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::toastErrorIcon, {}), t.semantic.danger);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::toastInfoIcon, {}), t.semantic.info);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::toastSuccessIcon, {}), t.semantic.success);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::toastWarningIcon, {}), t.semantic.warning);
	}

	TEST(EditorTheme, ViewportStatTextUsesTheme) {
		auto text = make_sptr<uikit::Text>(ReflowClassList { editor::ui::EditorUiComponentNames::viewportStat }, nullptr);

		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(editor::ui::makeEditorTheme({}));

		auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(text);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);

		const auto& style = text->getStyleAttributes();
		EXPECT_EQ(style.valueOf<attr::TextStyle::color>(), editor::ui::editorTokens.coal.n11);
		EXPECT_FLOAT_EQ(style.valueOf<attr::TextStyle::fontSize>(), 12.F);
	}

	TEST(EditorTheme, TooltipTextAndSpacersUseTheme) {
		using N = uikit::UikitComponentNames;
		const auto& t = editor::ui::editorTokens;

		auto text = make_sptr<uikit::Text>(ReflowClassList { N::tooltipText }, nullptr);

		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(editor::ui::makeEditorTheme({}));

		auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(text);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);

		const auto& style = text->getStyleAttributes();
		EXPECT_FLOAT_EQ(style.valueOf<attr::TextStyle::fontSize>(), 11.5F);
		EXPECT_EQ(style.valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);

		EXPECT_EQ(resolvedPaint(N::tooltip, {}).valueOf<attr::PaintStyle::borderRadius>(), math::fvec4 { 6.F });
		EXPECT_FLOAT_EQ(boxOf(N::tooltipPadX).minWidth.value, 8.F);
		EXPECT_FLOAT_EQ(boxOf(N::tooltipPadY).minHeight.value, 4.F);
		EXPECT_FLOAT_EQ(boxOf(N::tooltipKbdGap).minWidth.value, 6.F);
		EXPECT_FLOAT_EQ(t.size.tooltipKbdGap, 6.F);
	}

	TEST(EditorTheme, TabHeaderSizesUseTheme) {
		using N = uikit::UikitComponentNames;

		EXPECT_FLOAT_EQ(boxOf(N::tabBandPadStart).minWidth.value, 12.F);
		EXPECT_FLOAT_EQ(boxOf(N::tabBandPadEnd).minWidth.value, 10.F);
		EXPECT_FLOAT_EQ(boxOf(N::tabGap).minWidth.value, 4.F);
		EXPECT_FLOAT_EQ(boxOf(N::tabPadX).minWidth.value, 11.F);
		EXPECT_FLOAT_EQ(boxOf(N::tabPadY).minHeight.value, 5.F);
		EXPECT_FLOAT_EQ(boxOf(N::tabContentGap).minWidth.value, 6.F);
	}

	TEST(EditorTheme, InteractiveStatesResolve) {
		const auto& t = editor::ui::editorTokens;
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ InteractiveStateFlagBits::eHover })), t.coal.n2);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ InteractiveStateFlagBits::eSelected })), t.coal.n4);
		EXPECT_EQ(resolvedTint(editor::ui::EditorUiComponentNames::menuItem, states({ InteractiveStateFlagBits::eHover })), t.coal.n5);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::treeRow, states({ InteractiveStateFlagBits::eSelected })), t.frost.v800);
		EXPECT_EQ(
			resolvedPaint(uikit::UikitComponentNames::button, states({ InteractiveStateFlagBits::eFocus })).valueOf<attr::PaintStyle::borderColor>(),
			t.frost.v500
		);
	}

	TEST(EditorTheme, DropdownRowsLeaveHoverToTheHighlight) {
		const auto& t = editor::ui::editorTokens;
		using enum InteractiveStateFlagBits;
		const auto row = uikit::UikitComponentNames::dropdownRow;
		EXPECT_EQ(resolvedTint(row, states({ eHover })), resolvedTint(row, states({})));
		EXPECT_EQ(resolvedTint(row, states({ eSelected, eHover })), t.coal.n5);
	}

	TEST(EditorTheme, MenuRowsHaveNoFocusFill) {
		using enum InteractiveStateFlagBits;
		const auto row = editor::ui::EditorUiComponentNames::menuItem;
		EXPECT_EQ(resolvedTint(row, states({ eFocus })), resolvedTint(row, states({})));
	}

	TEST(EditorTheme, PressAndSelectionWinOverHover) {
		const auto& t = editor::ui::editorTokens;
		using enum InteractiveStateFlagBits;
		EXPECT_EQ(resolvedTint(editor::ui::EditorUiComponentNames::menuItem, states({ eHover, ePress })), t.coal.n4);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::button, states({ eHover, ePress })), t.coal.n5);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::treeRow, states({ eSelected, eHover })), t.frost.v800);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ eSelected, eHover })), t.coal.n4);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::button, states({ eFocus, eHover })), t.coal.n6);

		// Buttons carry no selected layer.
		const auto focusedSelectedButton = resolvedPaint(uikit::UikitComponentNames::button, states({ eFocus, eSelected }));
		EXPECT_EQ(focusedSelectedButton.valueOf<attr::PaintStyle::tint>(), t.coal.n5);
		EXPECT_EQ(focusedSelectedButton.valueOf<attr::PaintStyle::borderColor>(), t.frost.v500);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ eFocus, eSelected })), t.coal.n4);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::treeRow, states({ eFocus, eSelected })), t.frost.v800);
	}

	TEST(EditorTheme, FieldStateStrip) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		using P = attr::PaintStyle;
		const auto ringFocus = editor::ui::withAlpha(t.frost.v500, 0.18F);
		const auto ringBad = editor::ui::withAlpha(t.semantic.danger, 0.15F);

		const auto idle = resolvedPaint(uikit::UikitComponentNames::field, {});
		EXPECT_EQ(idle.valueOf<P::tint>(), t.coal.n2);
		EXPECT_EQ(idle.valueOf<P::borderColor>(), t.coal.n6);
		EXPECT_FLOAT_EQ(idle.valueOf<P::ringWidth>(), 0.F);

		const auto hover = resolvedPaint(uikit::UikitComponentNames::field, states({ eHover }));
		EXPECT_EQ(hover.valueOf<P::tint>(), t.coal.n4);
		EXPECT_EQ(hover.valueOf<P::borderColor>(), t.coal.n7);

		for (const auto mask : { states({ eFocus }), states({ eFocus, eHover }) }) {
			const auto p = resolvedPaint(uikit::UikitComponentNames::field, mask);
			EXPECT_EQ(p.valueOf<P::tint>(), t.coal.n2);
			EXPECT_EQ(p.valueOf<P::borderColor>(), t.frost.v500);
			EXPECT_EQ(p.valueOf<P::ringColor>(), ringFocus);
			EXPECT_FLOAT_EQ(p.valueOf<P::ringWidth>(), 3.F);
		}

		const auto bad = resolvedPaint(uikit::UikitComponentNames::field, states({ eInvalid }));
		EXPECT_EQ(bad.valueOf<P::tint>(), t.coal.n2);
		EXPECT_EQ(bad.valueOf<P::borderColor>(), t.semantic.danger);
		EXPECT_EQ(bad.valueOf<P::ringColor>(), ringBad);
		EXPECT_FLOAT_EQ(bad.valueOf<P::ringWidth>(), 3.F);

		const auto badFocus = resolvedPaint(uikit::UikitComponentNames::field, states({ eFocus, eInvalid }));
		EXPECT_EQ(badFocus.valueOf<P::tint>(), t.coal.n2);
		EXPECT_EQ(badFocus.valueOf<P::borderColor>(), t.semantic.danger);
		EXPECT_EQ(badFocus.valueOf<P::ringColor>(), ringBad);
		EXPECT_FLOAT_EQ(badFocus.valueOf<P::ringWidth>(), 3.F);

		const auto badHover = resolvedPaint(uikit::UikitComponentNames::field, states({ eHover, eInvalid }));
		EXPECT_EQ(badHover.valueOf<P::tint>(), t.coal.n4);
		EXPECT_EQ(badHover.valueOf<P::borderColor>(), t.semantic.danger);
		EXPECT_EQ(badHover.valueOf<P::ringColor>(), ringBad);
		EXPECT_FLOAT_EQ(badHover.valueOf<P::ringWidth>(), 3.F);

		const auto off = resolvedPaint(uikit::UikitComponentNames::field, states({ eDisable, eHover }));
		EXPECT_EQ(off.valueOf<P::tint>(), editor::ui::withAlpha(t.coal.n2, 0.45F));
		EXPECT_EQ(off.valueOf<P::borderColor>(), editor::ui::withAlpha(t.coal.n6, 0.45F));
		EXPECT_FLOAT_EQ(off.valueOf<P::ringWidth>(), 0.F);
	}

	// The theme cannot tell read-only from disabled, so both keep the focus ring
	TEST(EditorTheme, ReadOnlyFieldShowsFocus) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		using P = attr::PaintStyle;

		const auto paint = resolvedPaint(uikit::UikitComponentNames::field, states({ eDisable, eHover, eFocus }));

		EXPECT_EQ(paint.valueOf<P::tint>(), editor::ui::withAlpha(t.coal.n2, 0.45F));
		EXPECT_EQ(paint.valueOf<P::borderColor>(), t.frost.v500);
		EXPECT_EQ(paint.valueOf<P::ringColor>(), editor::ui::withAlpha(t.frost.v500, 0.18F));
		EXPECT_FLOAT_EQ(paint.valueOf<P::ringWidth>(), 3.F);
	}

	TEST(EditorTheme, TreeRowSelectionBarAndOutline) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		using P = attr::PaintStyle;
		const auto base = resolvedTint(uikit::UikitComponentNames::treeRow, {});

		const auto sel = resolvedPaint(uikit::UikitComponentNames::treeRow, states({ eSelected }));
		EXPECT_EQ(sel.valueOf<P::tint>(), t.frost.v800);
		EXPECT_EQ(sel.valueOf<P::barColor>(), t.frost.v500);
		EXPECT_FLOAT_EQ(sel.valueOf<P::barWidth>(), 2.F);

		const auto selHover = resolvedPaint(uikit::UikitComponentNames::treeRow, states({ eSelected, eHover }));
		EXPECT_EQ(selHover.valueOf<P::tint>(), t.frost.v800);
		EXPECT_FLOAT_EQ(selHover.valueOf<P::barWidth>(), 2.F);

		const auto focus = resolvedPaint(uikit::UikitComponentNames::treeRow, states({ eFocus }));
		EXPECT_EQ(focus.valueOf<P::tint>(), base);
		EXPECT_EQ(focus.valueOf<P::borderColor>(), t.frost.v500);
		EXPECT_FLOAT_EQ(focus.valueOf<P::borderWidth>(), t.size.border);
		EXPECT_FLOAT_EQ(focus.valueOf<P::barWidth>(), 0.F);

		const auto both = resolvedPaint(uikit::UikitComponentNames::treeRow, states({ eFocus, eSelected }));
		EXPECT_EQ(both.valueOf<P::tint>(), t.frost.v800);
		EXPECT_EQ(both.valueOf<P::borderColor>(), t.frost.v500);
		EXPECT_FLOAT_EQ(both.valueOf<P::barWidth>(), 2.F);

		const auto all = resolvedPaint(uikit::UikitComponentNames::treeRow, states({ eFocus, eSelected, eHover }));
		EXPECT_EQ(all.valueOf<P::tint>(), t.frost.v800);
		EXPECT_EQ(all.valueOf<P::borderColor>(), t.frost.v500);
		EXPECT_EQ(all.valueOf<P::barColor>(), t.frost.v500);
		EXPECT_FLOAT_EQ(all.valueOf<P::barWidth>(), 2.F);
	}

	TEST(EditorTheme, FocusKeepsTabFill) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ eFocus })), resolvedTint(uikit::UikitComponentNames::tab, {}));
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ eFocus, eSelected })), t.coal.n4);
	}

	TEST(EditorTheme, FieldTextHasCaretAndSelectionColor) {
		const auto input = uikit::makeInputText();
		const auto text = input->valueText();
		ASSERT_NE(text, nullptr);

		mountThemed(input);

		const auto& style = text->getStyleAttributes();
		const auto caret = editor::ui::editorTokens.frost.v500;
		EXPECT_EQ(style.valueOf<attr::TextStyle::caretColor>(), caret);
		EXPECT_EQ(style.valueOf<attr::TextStyle::selectionColor>(), editor::ui::withAlpha(caret, 0.30F));
		EXPECT_EQ(style.valueOf<attr::TextStyle::fontSize>(), 13);
	}

	TEST(EditorTheme, LabelsAndValuesHaveAHighlight) {

		const auto mark = editor::ui::withAlpha(editor::ui::editorTokens.frost.v500, 0.22F);

		const auto components = std::array {
			uikit::UikitComponentNames::fieldLabelText,
			uikit::UikitComponentNames::fieldText,
			uikit::UikitComponentNames::segmentText
		};
		for (const auto component : components) {
			const auto style = resolvedText(component, {});
			EXPECT_EQ(style.valueOf<attr::TextStyle::highlightColor>(), mark) << component;
		}
	}

	TEST(EditorTheme, FieldTextIsN12WithEndEllipsis) {
		const auto input = uikit::makeInputText();
		mountThemed(input);

		const auto& style = input->valueText()->getStyleAttributes();
		EXPECT_EQ(style.valueOf<attr::TextStyle::color>(), editor::ui::editorTokens.coal.n12);
		EXPECT_FLOAT_EQ(style.valueOf<attr::TextStyle::fontSize>(), 13.F);
		EXPECT_EQ(style.valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::end);
		EXPECT_EQ(style.valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
	}

	TEST(EditorTheme, FieldUnitAndMonoText) {
		const auto& t = editor::ui::editorTokens;

		const auto number = uikit::makeInputFloat("m");
		mountThemed(number);
		const auto row = Cast<uikit::HorizontalLayout>((*number->getContent()->children())[1]);
		ASSERT_NE(row, nullptr);
		ASSERT_EQ(row->children()->size(), 5uz);
		const auto unit = Cast<uikit::Text>((*row->children())[3]);
		ASSERT_NE(unit, nullptr);

		const auto& unitStyle = unit->getStyleAttributes();
		EXPECT_FLOAT_EQ(unitStyle.valueOf<attr::TextStyle::fontSize>(), 11.5F);
		EXPECT_EQ(unitStyle.valueOf<attr::TextStyle::color>(), t.coal.n9);
		EXPECT_EQ(unitStyle.valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::off);
		EXPECT_EQ(unitStyle.valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);

		const auto path = uikit::makeInputText(uikit::UikitComponentNames::fieldMonoText);
		mountThemed(path);
		const auto& monoStyle = path->valueText()->getStyleAttributes();
		EXPECT_FLOAT_EQ(monoStyle.valueOf<attr::TextStyle::fontSize>(), 11.5F);
		EXPECT_EQ(monoStyle.valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::front);
		EXPECT_EQ(monoStyle.valueOf<attr::TextStyle::caretColor>(), t.frost.v500);
	}

	TEST(EditorTheme, UnitFieldPartsReachTheLine) {
		using N = uikit::UikitComponentNames;

		const auto radius = resolvedPaint(N::unitFieldFill, {}).valueOf<attr::PaintStyle::borderRadius>();
		const auto host = make_sptr<uikit::Surface>();
		host->component = String { N::unitFieldFillHost };
		mountThemed(host);

		EXPECT_EQ(radius, (math::fvec4 { 0.F, 5.F, 5.F, 0.F }));
		EXPECT_EQ(host->getLayoutAttributes().valueOf<attr::BoxLayout::padding>(), (Padding { 0.F, 1.F, 1.F, 1.F }));
	}

	// An input may have been themed with its own ring room before it joined the frame
	TEST(EditorTheme, UnitFieldPartDropsTheRingRoom) {
		const auto part = make_sptr<uikit::Surface>();
		part->getLayoutAttributes().update<attr::BoxLayout::padding>(Padding { 3.F });
		part->component = String { uikit::UikitComponentNames::unitFieldPart };

		mountThemed(part);

		EXPECT_EQ(part->getLayoutAttributes().valueOf<attr::BoxLayout::padding>(), Padding { 0.F });
	}

	TEST(EditorTheme, FieldRingFitsReservedSpace) {
		using enum InteractiveStateFlagBits;
		for (const auto mask : { states({ eFocus }), states({ eInvalid }), states({ eWarning }) }) {
			const auto paint = resolvedPaint(uikit::UikitComponentNames::field, mask);
			EXPECT_LE(paint.valueOf<attr::PaintStyle::ringWidth>(), editor::ui::editorTokens.size.fieldRingSpace);
		}
	}

	TEST(EditorTheme, FieldWarningStateHasRing) {
		const auto paint = resolvedPaint(uikit::UikitComponentNames::field, states({ InteractiveStateFlagBits::eWarning }));
		const auto warning = editor::ui::editorTokens.semantic.warning;
		EXPECT_EQ(paint.valueOf<attr::PaintStyle::borderColor>(), warning);
		EXPECT_EQ(paint.valueOf<attr::PaintStyle::ringColor>(), editor::ui::withAlpha(warning, 0.15F));
	}

	TEST(EditorTheme, FieldInvalidAndWarningCombine) {
		const auto paint = resolvedPaint(
			uikit::UikitComponentNames::field,
			states({ InteractiveStateFlagBits::eInvalid, InteractiveStateFlagBits::eWarning })
		);
		const auto danger = editor::ui::editorTokens.semantic.danger;
		EXPECT_EQ(paint.valueOf<attr::PaintStyle::borderColor>(), danger);
		EXPECT_EQ(paint.valueOf<attr::PaintStyle::ringColor>(), editor::ui::withAlpha(danger, 0.15F));
	}

	TEST(EditorTheme, DangerTextToken) {
		EXPECT_EQ(editor::ui::editorTokens.semantic.dangerText, (engine::color { 247.F, 163.F, 166.F, 255.F }));
	}

	TEST(EditorTheme, EveryShellComponentIsRegistered) {
		const auto theme = editor::ui::makeEditorTheme({});
		for (const auto key : std::array {
				uikit::UikitComponentNames::tabStack,
				uikit::UikitComponentNames::tab,
				uikit::UikitComponentNames::island,
				uikit::UikitComponentNames::islandDivider,
				uikit::UikitComponentNames::islandAction,
				uikit::UikitComponentNames::splitHandle,
				uikit::UikitComponentNames::tabTitle,
				uikit::UikitComponentNames::tabSlot,
				uikit::UikitComponentNames::tabDirty,
				uikit::UikitComponentNames::tabClose,
				editor::ui::EditorUiComponentNames::tabIcon,
				uikit::UikitComponentNames::edgeStrip,
				editor::ui::EditorUiComponentNames::statusFooter,
				editor::ui::EditorUiComponentNames::panelPlaceholder,
				uikit::UikitComponentNames::dialogScrim,
				uikit::UikitComponentNames::dialogCard,
				editor::ui::EditorUiComponentNames::popover,
				uikit::UikitComponentNames::notificationHistory,
				uikit::UikitComponentNames::tooltip,
				uikit::UikitComponentNames::tooltipText,
				uikit::UikitComponentNames::tooltipPadX,
				uikit::UikitComponentNames::tooltipPadY,
				uikit::UikitComponentNames::tooltipKbdGap,
				uikit::UikitComponentNames::toastInfo,
				uikit::UikitComponentNames::toastSuccess,
				uikit::UikitComponentNames::toastWarning,
				uikit::UikitComponentNames::toastError,
				uikit::UikitComponentNames::toastInfoIcon,
				uikit::UikitComponentNames::toastSuccessIcon,
				uikit::UikitComponentNames::toastWarningIcon,
				uikit::UikitComponentNames::toastErrorIcon,
				uikit::UikitComponentNames::button,
				uikit::UikitComponentNames::ghostButton,
				uikit::UikitComponentNames::buttonText,
				uikit::UikitComponentNames::buttonPad,
				uikit::UikitComponentNames::buttonPadSmall,
				uikit::UikitComponentNames::buttonIconGap,
				uikit::UikitComponentNames::buttonSmall,
				uikit::UikitComponentNames::buttonTextSmall,
				uikit::UikitComponentNames::primaryButton,
				uikit::UikitComponentNames::primaryButtonText,
				uikit::UikitComponentNames::primaryButtonSmall,
				uikit::UikitComponentNames::primaryButtonTextSmall,
				uikit::UikitComponentNames::destructiveButton,
				uikit::UikitComponentNames::destructiveButtonText,
				uikit::UikitComponentNames::destructiveButtonSmall,
				uikit::UikitComponentNames::destructiveButtonTextSmall,
				uikit::UikitComponentNames::ghostButtonText,
				uikit::UikitComponentNames::ghostButtonSmall,
				uikit::UikitComponentNames::ghostButtonTextSmall,
				editor::ui::EditorUiComponentNames::menuItem,
				uikit::UikitComponentNames::treeRow,
				editor::ui::EditorUiComponentNames::assetTile,
				"[Card] > background"sv,
				"[Menu] > background"sv,
				uikit::UikitComponentNames::field,
				uikit::UikitComponentNames::fieldText,
				uikit::UikitComponentNames::fieldHost,
				uikit::UikitComponentNames::fieldPad,
				uikit::UikitComponentNames::fieldGap,
				uikit::UikitComponentNames::fieldUnitText,
				uikit::UikitComponentNames::fieldMonoText,
				uikit::UikitComponentNames::fieldMixedText,
				uikit::UikitComponentNames::fieldLabelText,
				uikit::UikitComponentNames::fieldChangedDot,
				uikit::UikitComponentNames::fieldLabelGap,
				uikit::UikitComponentNames::fieldReset,
				uikit::UikitComponentNames::fieldResetText,
				"[MenuSpacer] > line"sv,
				"[DropMarkers]"sv,
				editor::ui::EditorUiComponentNames::viewportStat,
				uikit::UikitComponentNames::vectorTab,
				uikit::UikitComponentNames::vectorTabX,
				uikit::UikitComponentNames::vectorTabY,
				uikit::UikitComponentNames::vectorTabZ,
				uikit::UikitComponentNames::vectorTabText,
				uikit::UikitComponentNames::vectorLink,
				uikit::UikitComponentNames::vectorLinkIcon,
				editor::ui::EditorUiComponentNames::shellBase,
				editor::ui::EditorUiComponentNames::statusFooterDivider,
				editor::ui::EditorUiComponentNames::statusFooterText,
				editor::ui::EditorUiComponentNames::headerBar,
				editor::ui::EditorUiComponentNames::headerMenuText,
				editor::ui::EditorUiComponentNames::ctrlkField,
				editor::ui::EditorUiComponentNames::ctrlkText,
				editor::ui::EditorUiComponentNames::windowButton,
				editor::ui::EditorUiComponentNames::windowCloseButton,
				editor::ui::EditorUiComponentNames::windowGlyph,
				editor::ui::EditorUiComponentNames::kitGalleryCaption,
				uikit::UikitComponentNames::kbd,
				uikit::UikitComponentNames::kbdText,
				uikit::UikitComponentNames::chip,
				uikit::UikitComponentNames::chipText,
				uikit::UikitComponentNames::badge,
				uikit::UikitComponentNames::badgeText,
				uikit::UikitComponentNames::badgeBad,
				uikit::UikitComponentNames::badgeBadText,
				uikit::UikitComponentNames::badgeWarn,
				uikit::UikitComponentNames::badgeWarnText,
				uikit::UikitComponentNames::badgeOk,
				uikit::UikitComponentNames::badgeOkText,
				uikit::UikitComponentNames::badgeInfo,
				uikit::UikitComponentNames::badgeInfoText,
				uikit::UikitComponentNames::dot,
				uikit::UikitComponentNames::dotOk,
				uikit::UikitComponentNames::dotWarn,
				uikit::UikitComponentNames::dotBad,
				uikit::UikitComponentNames::dotInfo,
				uikit::UikitComponentNames::noticeWarn,
				uikit::UikitComponentNames::noticeWarnText,
				uikit::UikitComponentNames::noticeBad,
				uikit::UikitComponentNames::noticeBadText,
				uikit::UikitComponentNames::noticeInfo,
				uikit::UikitComponentNames::noticeInfoText,
				uikit::UikitComponentNames::noticeGrey,
				uikit::UikitComponentNames::noticeGreyText,
				uikit::UikitComponentNames::noticeIconGap,
				uikit::UikitComponentNames::noticePadX,
				uikit::UikitComponentNames::noticePadY,
				uikit::UikitComponentNames::segment,
				uikit::UikitComponentNames::segmentItem,
				uikit::UikitComponentNames::segmentText,
				uikit::UikitComponentNames::segmentPad,
				uikit::UikitComponentNames::segmentGap,
				uikit::UikitComponentNames::checkboxLamp,
				uikit::UikitComponentNames::checkboxTick,
				uikit::UikitComponentNames::checkboxText,
				uikit::UikitComponentNames::checkboxGap,
				uikit::UikitComponentNames::checkboxGlyphOff,
				uikit::UikitComponentNames::checkboxLampOn,
				uikit::UikitComponentNames::checkboxMixed,
				uikit::UikitComponentNames::checkboxTickOn,
				uikit::UikitComponentNames::toggleTrack,
				uikit::UikitComponentNames::toggleKnob,
				uikit::UikitComponentNames::togglePad,
				uikit::UikitComponentNames::checkboxBox,
				uikit::UikitComponentNames::toggleHost,
				uikit::UikitComponentNames::sliderTrack,
				uikit::UikitComponentNames::sliderBar,
				uikit::UikitComponentNames::sliderFill,
				uikit::UikitComponentNames::sliderHandle,
				uikit::UikitComponentNames::sliderHandleMixed,
				uikit::UikitComponentNames::sliderGap,
				uikit::UikitComponentNames::directionGap,
				uikit::UikitComponentNames::directionNumberLabel,
				uikit::UikitComponentNames::sliderNumber,
				uikit::UikitComponentNames::rangeNumber,
				uikit::UikitComponentNames::cascadeTrack,
				uikit::UikitComponentNames::cascadeAxis,
				uikit::UikitComponentNames::cascadeSegment,
				uikit::UikitComponentNames::cascadeSegmentAlt,
				uikit::UikitComponentNames::cascadeSegmentFar,
				uikit::UikitComponentNames::cascadeSegmentFarAlt,
				uikit::UikitComponentNames::cascadeBorder,
				uikit::UikitComponentNames::cascadeBorderMixed,
				uikit::UikitComponentNames::cascadeLabel,
				uikit::UikitComponentNames::cascadeEndText
			}) {
			EXPECT_NE(theme.getComponentStyle(key), None) << key;
		}
	}

	TEST(EditorTheme, SliderMixedHandleKeepsBox) {
		const auto plain = boxOf(uikit::UikitComponentNames::sliderHandle);
		const auto mixed = boxOf(uikit::UikitComponentNames::sliderHandleMixed);

		EXPECT_FLOAT_EQ(plain.minWidth.value, editor::ui::editorTokens.size.sliderHandle);
		EXPECT_FLOAT_EQ(mixed.minWidth.value, plain.minWidth.value);
		EXPECT_FLOAT_EQ(mixed.maxWidth.value, plain.maxWidth.value);
		EXPECT_FLOAT_EQ(mixed.minHeight.value, plain.minHeight.value);
		EXPECT_FLOAT_EQ(mixed.maxHeight.value, plain.maxHeight.value);
	}

	TEST(EditorTheme, CascadeMixedBorderKeepsBox) {
		const auto plain = boxOf(uikit::UikitComponentNames::cascadeBorder);
		const auto mixed = boxOf(uikit::UikitComponentNames::cascadeBorderMixed);

		EXPECT_FLOAT_EQ(plain.minWidth.value, editor::ui::editorTokens.size.sliderHandle);
		EXPECT_FLOAT_EQ(plain.minHeight.value, editor::ui::editorTokens.size.cascadeBorderHeight);
		EXPECT_FLOAT_EQ(mixed.minWidth.value, plain.minWidth.value);
		EXPECT_FLOAT_EQ(mixed.maxWidth.value, plain.maxWidth.value);
		EXPECT_FLOAT_EQ(mixed.minHeight.value, plain.minHeight.value);
		EXPECT_FLOAT_EQ(mixed.maxHeight.value, plain.maxHeight.value);
	}

	TEST(EditorTheme, ColourPartsResolveTheirPaint) {
		using P = attr::PaintStyle;
		using N = uikit::UikitComponentNames;
		using enum InteractiveStateFlagBits;

		const auto& t = editor::ui::editorTokens;
		const auto& n = t.coal;
		const auto& sz = t.size;
		const auto clear = editor::ui::withAlpha(n.n0, 0.F);
		// n12 (236, 236, 238) at 0.4 over n3 (21, 21, 24), written out so a wrong blend fails
		const auto locked = engine::color { 107.F, 107.F, 109.6F, 255.F };
		const auto white = engine::color { 255.F, 255.F, 255.F, 38.25F };
		const auto black = engine::color { 0.F, 0.F, 0.F, 135.15F };
		const auto frost = t.frost.v500;

		struct Look {
			StringView component;
			StyleStates states;
			Opt<engine::color> fill;
			engine::color border;
			f32 borderWidth;
			engine::color ring;
			f32 ringWidth;
			f32 radius;
		};

		const auto dark = sz.colorHandleDarkRing;
		const auto ring = sz.sliderHandleRing;
		const auto looks = std::array {
			Look { N::colorBarHandle, states({}), n.n12, clear, 0.F, black, dark, 3.F },
			Look { N::colorBarHandle, states({ eHover }), n.n11, clear, 0.F, black, dark, 3.F },
			Look { N::colorBarHandle, states({ eFocus }), n.n12, clear, 0.F, frost, ring, 3.F },
			Look { N::colorBarHandle, states({ eDisable }), locked, clear, 0.F, black, dark, 3.F },
			Look { N::colorBarHandle, states({ eFocus, eDisable }), locked, clear, 0.F, black, dark, 3.F },
			Look { N::colorAreaHandle, states({}), clear, n.n12, 2.F, black, dark, 6.F },
			Look { N::colorAreaHandle, states({ eHover }), clear, n.n11, 2.F, black, sz.colorHandleDarkRingHover, 6.F },
			Look { N::colorAreaHandle, states({ eFocus }), clear, n.n12, 2.F, frost, ring, 6.F },
			Look { N::colorAreaHandle, states({ eDisable }), clear, locked, 2.F, black, dark, 6.F },
			Look { N::colorAreaHandle, states({ eFocus, eDisable }), clear, locked, 2.F, black, dark, 6.F },
			Look { N::colorAreaHandle, states({ eHover, eFocus }), clear, n.n11, 2.F, frost, ring, 6.F },
			Look { N::colorAreaHandle, states({ eHover, eDisable }), clear, locked, 2.F, black, dark, 6.F },
			Look { N::colorSwatch, states({}), None, white, 1.F, clear, 0.F, 4.F },
			Look { N::colorSwatch, states({ eHover }), None, n.n12, 1.F, clear, 0.F, 4.F },
			Look { N::colorSwatch, states({ eFocus }), None, white, 1.F, frost, ring, 4.F },
			Look { N::colorSwatchRecent, states({}), None, white, 1.F, clear, 0.F, 4.F },
			Look { N::colorSwatchRecent, states({ eHover }), None, n.n12, 1.F, clear, 0.F, 4.F },
			Look { N::colorSwatchRecent, states({ eFocus }), None, white, 1.F, frost, ring, 4.F },
			Look { N::colorSwatchEmpty, states({}), n.n3, white, 1.F, clear, 0.F, 4.F },
			Look { N::colorSwatchEmpty, states({ eHover }), n.n3, white, 1.F, clear, 0.F, 4.F },
			Look { N::colorSwatchEmpty, states({ eFocus }), n.n3, white, 1.F, clear, 0.F, 4.F },
			Look { N::colorSwatchBefore, states({}), None, clear, 0.F, clear, 0.F, 4.F },
			Look { N::colorSwatchBefore, states({ eFocus }), None, clear, 0.F, clear, 0.F, 4.F },
			Look { N::colorSwatchNow, states({}), None, clear, 0.F, clear, 0.F, 0.F },
			Look { N::colorSwatchNow, states({ eFocus }), None, clear, 0.F, clear, 0.F, 0.F },
			Look { N::colorSwatchPair, states({}), clear, white, 1.F, clear, 0.F, 4.F }
		};

		const auto expectColor = [](const engine::color actual_, const engine::color expected_, const auto look_) {
			EXPECT_NEAR(actual_.x, expected_.x, 1.F) << look_;
			EXPECT_NEAR(actual_.y, expected_.y, 1.F) << look_;
			EXPECT_NEAR(actual_.z, expected_.z, 1.F) << look_;
			EXPECT_NEAR(actual_.w, expected_.w, 1.F) << look_;
		};

		for (auto i = 0uz; i < looks.size(); ++i) {
			const auto& look = looks[i];
			const auto paint = resolvedPaint(look.component, look.states);

			if (look.fill.has_value()) {
				expectColor(paint.valueOf<P::tint>(), look.fill.value(), i);
			}
			expectColor(paint.valueOf<P::borderColor>(), look.border, i);
			EXPECT_FLOAT_EQ(paint.valueOf<P::borderWidth>(), look.borderWidth) << i;
			EXPECT_FLOAT_EQ(paint.valueOf<P::ringWidth>(), look.ringWidth) << i;
			if (look.ringWidth > 0.F) {
				expectColor(paint.valueOf<P::ringColor>(), look.ring, i);
			}
			EXPECT_FLOAT_EQ(paint.valueOf<P::borderRadius>().x, look.radius) << i;
		}

		// The pair is rounded outside, the halves meet square
		const auto before = resolvedPaint(N::colorSwatchBefore, states({})).valueOf<P::borderRadius>();
		const auto now = resolvedPaint(N::colorSwatchNow, states({})).valueOf<P::borderRadius>();
		EXPECT_EQ(before, (math::fvec4 { 4.F, 0.F, 0.F, 4.F }));
		EXPECT_EQ(now, (math::fvec4 { 0.F, 4.F, 4.F, 0.F }));

		const auto expectSize = [](const StringView component_, const Opt<f32> width_, const Opt<f32> height_) {
			const auto box = boxOf(component_);
			if (width_.has_value()) {
				EXPECT_FLOAT_EQ(box.minWidth.value, width_.value()) << component_;
				EXPECT_FLOAT_EQ(box.maxWidth.value, width_.value()) << component_;
			}
			if (height_.has_value()) {
				EXPECT_FLOAT_EQ(box.minHeight.value, height_.value()) << component_;
				EXPECT_FLOAT_EQ(box.maxHeight.value, height_.value()) << component_;
			}
		};

		expectSize(N::colorArea, None, 140.F);
		expectSize(N::colorAreaHandle, 12.F, 12.F);
		expectSize(N::colorBar, None, 12.F);
		expectSize(N::colorBarTrack, None, 22.F);
		expectSize(N::colorBarHandle, 8.F, 16.F);
		expectSize(N::colorSwatch, 22.F, 20.F);
		expectSize(N::colorSwatchRecent, 22.F, 20.F);
		expectSize(N::colorSwatchBefore, 20.F, 28.F);
		expectSize(N::colorSwatchNow, 20.F, 28.F);
		expectSize(N::colorSwatchPair, 40.F, 28.F);

		EXPECT_FLOAT_EQ(boxOf(N::colorBarTrack).padding.x, ring);
		EXPECT_FLOAT_EQ(boxOf(N::colorBarTrack).padding.z, ring);
		for (const auto key : { N::colorAreaHue, N::colorAreaShade, N::colorBar }) {
			EXPECT_FLOAT_EQ(resolvedPaint(key, states({})).valueOf<P::borderRadius>().x, 6.F) << key;
		}
	}

	TEST(EditorTheme, NoStateChangesTheSizeOfAColourPart) {
		using N = uikit::UikitComponentNames;
		using enum InteractiveStateFlagBits;

		auto surface = make_sptr<uikit::Surface>();
		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(editor::ui::makeEditorTheme({}));
		auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(surface);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);
		const auto provisioner = surface->getEffectiveProvisioner();
		ASSERT_TRUE(provisioner.has_value());

		// A surface resolves its box without states, so the cascade is asked here for each one
		for (const auto key : {
				N::colorArea, N::colorAreaHue, N::colorAreaShade, N::colorAreaHandle, N::colorBar, N::colorBarTrack,
				N::colorBarHandle, N::colorSwatch, N::colorSwatchRecent, N::colorSwatchEmpty, N::colorSwatchBefore,
				N::colorSwatchNow, N::colorSwatchPair
		}) {
			auto classes = ReflowClassList {};
			classes.add(key);
			const auto sizeAt = [&](const StyleStates states_) {
				auto box = BoxLayoutAttributes {};
				theming::resolveStyle<BoxLayoutAttributes>(
					provisioner.value().getContext(), classes, states_,
					theming::StyleRule<BoxLayoutAttributes> {}, box
				);
				return std::array {
					box.valueOf<attr::BoxLayout::minWidth>().value, box.valueOf<attr::BoxLayout::maxWidth>().value,
					box.valueOf<attr::BoxLayout::minHeight>().value, box.valueOf<attr::BoxLayout::maxHeight>().value
				};
			};

			const auto idle = sizeAt({});
			for (const auto state : { eHover, eFocus, ePress, eDisable }) {
				EXPECT_EQ(sizeAt(StyleStates { state }), idle) << key << " " << static_cast<u32>(state);
			}
		}
	}

	TEST(EditorTheme, ADisabledSliderDimsItsWholeTrack) {
		expectTrackFollows(uikit::makeSlider());
	}

	TEST(EditorTheme, ADisabledCascadeSplitDimsItsWholeTrack) {
		expectTrackFollows(uikit::makeCascadeSplit(0.1F, 100.F, 4u));
	}

	TEST(EditorTheme, SliderStatesResolveTheirPaint) {
		using P = attr::PaintStyle;
		using N = uikit::UikitComponentNames;
		using enum InteractiveStateFlagBits;

		const auto& t = editor::ui::editorTokens;
		const auto& n = t.coal;
		const auto clear = editor::ui::withAlpha(n.n0, 0.F);
		// n12 (236, 236, 238) at 0.4 over n3 (21, 21, 24), written out so a wrong blend fails
		const auto locked = engine::color { 107.F, 107.F, 109.6F, 255.F };
		const auto dim = [](const engine::color color_) { return editor::ui::dimmed(color_); };

		struct Look {
			StringView component;
			StyleStates states;
			engine::color fill;
			engine::color border;
			f32 borderWidth;
			engine::color ring;
		};

		const auto states = [](std::initializer_list<InteractiveStateFlagBits> bits_) {
			auto result = StyleStates {};
			for (const auto bit : bits_) {
				result.unwrap |= static_cast<u8>(bit);
			}
			return result;
		};

		const auto b = t.size.border;
		const auto looks = std::array {
			Look { N::sliderHandle, states({}), n.n12, clear, 0.F, n.n3 },
			Look { N::sliderHandle, states({ eHover }), n.n11, clear, 0.F, n.n3 },
			Look { N::sliderHandle, states({ eFocus }), n.n12, clear, 0.F, t.frost.v500 },
			Look { N::sliderHandle, states({ eHover, eFocus }), n.n11, clear, 0.F, t.frost.v500 },
			Look { N::sliderHandle, states({ eDisable }), locked, clear, 0.F, n.n3 },
			Look { N::sliderHandle, states({ eFocus, eDisable }), locked, clear, 0.F, n.n3 },
			Look { N::sliderHandleMixed, states({}), n.n3, n.n12, b, n.n3 },
			Look { N::sliderHandleMixed, states({ eHover }), n.n3, n.n12, b, n.n3 },
			Look { N::sliderHandleMixed, states({ eFocus }), n.n3, n.n12, b, t.frost.v500 },
			Look { N::sliderHandleMixed, states({ eHover, eFocus }), n.n3, n.n12, b, t.frost.v500 },
			Look { N::sliderHandleMixed, states({ eDisable }), n.n3, locked, b, n.n3 },
			Look { N::sliderHandleMixed, states({ eFocus, eDisable }), n.n3, locked, b, n.n3 }
		};

		const auto expectColor = [](const engine::color actual_, const engine::color expected_, const auto look_) {
			EXPECT_NEAR(actual_.x, expected_.x, 1.F) << look_;
			EXPECT_NEAR(actual_.y, expected_.y, 1.F) << look_;
			EXPECT_NEAR(actual_.z, expected_.z, 1.F) << look_;
			EXPECT_NEAR(actual_.w, expected_.w, 1.F) << look_;
		};

		for (auto i = 0uz; i < looks.size(); ++i) {
			const auto& look = looks[i];
			const auto paint = resolvedPaint(look.component, look.states);

			expectColor(paint.valueOf<P::tint>(), look.fill, i);
			expectColor(paint.valueOf<P::borderColor>(), look.border, i);
			EXPECT_FLOAT_EQ(paint.valueOf<P::borderWidth>(), look.borderWidth) << i;
			EXPECT_EQ(paint.valueOf<P::ringColor>(), look.ring) << i;
			EXPECT_FLOAT_EQ(paint.valueOf<P::ringWidth>(), t.size.sliderHandleRing) << i;
		}

		// A focused border rings frost, disabled it drops the ring
		for (const auto key : { N::cascadeBorder, N::cascadeBorderMixed }) {
			const auto focused = resolvedPaint(key, states({ eFocus }));
			EXPECT_EQ(focused.valueOf<P::ringColor>(), t.frost.v500) << key;
			EXPECT_FLOAT_EQ(focused.valueOf<P::ringWidth>(), t.size.sliderHandleRing) << key;
			const auto off = resolvedPaint(key, states({ eFocus, eDisable }));
			EXPECT_FLOAT_EQ(off.valueOf<P::ringWidth>(), 0.F) << key;
		}
		expectColor(resolvedTint(N::cascadeBorder, states({ eDisable })), locked, N::cascadeBorder);
		expectColor(resolvedTint(N::cascadeBorderMixed, states({ eDisable })), n.n3, N::cascadeBorderMixed);
		const auto mixedOff = resolvedPaint(N::cascadeBorderMixed, states({ eDisable }));
		expectColor(mixedOff.valueOf<P::borderColor>(), locked, N::cascadeBorderMixed);

		// Opaque, or the bar shows through a locked handle
		EXPECT_FLOAT_EQ(resolvedTint(N::sliderHandle, states({ eDisable })).w, 255.F);
		EXPECT_FLOAT_EQ(resolvedTint(N::sliderHandleMixed, states({ eDisable })).w, 255.F);

		EXPECT_EQ(resolvedTint(N::sliderBar, states({})), n.n6);
		EXPECT_EQ(resolvedTint(N::sliderBar, states({ eDisable })), dim(n.n6));
		EXPECT_EQ(resolvedTint(N::sliderFill, states({})), t.frost.v700);
		EXPECT_EQ(resolvedTint(N::sliderFill, states({ eDisable })), dim(t.frost.v700));
	}

	TEST(EditorTheme, ShellHeightsComeFromTokens) {
		const auto expectFixed = [](const StringView key_, const f32 height_, const Opt<f32> width_ = None) {
			const auto box = boxOf(key_);
			EXPECT_EQ(box.minHeight.type, ReflowUnitType::eAbsolute) << key_;
			EXPECT_FLOAT_EQ(box.minHeight.value, height_) << key_;
			EXPECT_FLOAT_EQ(box.maxHeight.value, height_) << key_;

			if (width_.has_value()) {
				EXPECT_FLOAT_EQ(box.minWidth.value, width_.value()) << key_;
				EXPECT_FLOAT_EQ(box.maxWidth.value, width_.value()) << key_;
			}
		};

		expectFixed(uikit::UikitComponentNames::tabStack, 34.F);
		expectFixed(uikit::UikitComponentNames::islandDivider, 1.F);
		// The slot keeps one size for the glyph, the dot and the empty state, so hover never resizes it.
		expectFixed(uikit::UikitComponentNames::tabSlot, 14.F, 14.F);
		expectFixed(uikit::UikitComponentNames::tabDirty, 6.F, 6.F);
		expectFixed(uikit::UikitComponentNames::splitHandle, 8.F, 8.F);
		expectFixed(uikit::UikitComponentNames::islandAction, 26.F, 26.F);
		expectFixed(editor::ui::EditorUiComponentNames::tabIcon, 16.F, 16.F);
		EXPECT_FLOAT_EQ(boxOf(uikit::UikitComponentNames::islandDivider).minWidth.value, 0.F);
	}

	TEST(EditorTheme, FooterMetrics) {
		const auto& t = editor::ui::editorTokens;
		using editor::ui::EditorUiComponentNames;
		const auto footer = heightOf(EditorUiComponentNames::statusFooter);
		EXPECT_FLOAT_EQ(footer.first.value, 26.F);
		EXPECT_FLOAT_EQ(footer.second.value, 26.F);
		EXPECT_EQ(resolvedTint(EditorUiComponentNames::statusFooterDivider, {}), t.coal.n4);
		const auto divider = heightOf(EditorUiComponentNames::statusFooterDivider);
		EXPECT_FLOAT_EQ(divider.first.value, 1.F);
		EXPECT_FLOAT_EQ(divider.second.value, 1.F);
		EXPECT_EQ(resolvedTint(EditorUiComponentNames::shellBase, {}), t.coal.n1);
	}

	TEST(EditorTheme, HeaderMetrics) {
		const auto& t = editor::ui::editorTokens;
		using editor::ui::EditorUiComponentNames;
		const auto bar = heightOf(EditorUiComponentNames::headerBar);
		EXPECT_FLOAT_EQ(bar.first.value, 38.F);
		EXPECT_FLOAT_EQ(bar.second.value, 38.F);
		EXPECT_EQ(resolvedTint(EditorUiComponentNames::headerBar, {}), t.coal.n1);

		const auto field = boxOf(EditorUiComponentNames::ctrlkField);
		EXPECT_FLOAT_EQ(field.minWidth.value, 360.F);
		EXPECT_FLOAT_EQ(field.maxWidth.value, 360.F);
		EXPECT_FLOAT_EQ(field.minHeight.value, 26.F);
		EXPECT_FLOAT_EQ(field.maxHeight.value, 26.F);
		const auto fieldPaint = resolvedPaint(EditorUiComponentNames::ctrlkField, {});
		EXPECT_EQ(fieldPaint.valueOf<attr::PaintStyle::tint>(), t.coal.n3);
		EXPECT_EQ(fieldPaint.valueOf<attr::PaintStyle::borderColor>(), t.coal.n5);
		EXPECT_EQ(fieldPaint.valueOf<attr::PaintStyle::borderRadius>(), math::fvec4 { 6.F });
		EXPECT_FLOAT_EQ(fieldPaint.valueOf<attr::PaintStyle::borderWidth>(), 1.F);

		const auto kbd = resolvedPaint(uikit::UikitComponentNames::kbd, {});
		EXPECT_EQ(kbd.valueOf<attr::PaintStyle::tint>(), t.coal.n6);
		EXPECT_EQ(kbd.valueOf<attr::PaintStyle::borderRadius>(), math::fvec4 { 4.F });
		EXPECT_FLOAT_EQ(kbd.valueOf<attr::PaintStyle::borderWidth>(), 0.F);
	}

	TEST(EditorTheme, LabelSurfacesCascade) {
		const auto& t = editor::ui::editorTokens;
		using N = uikit::UikitComponentNames;
		const auto expectSurface = [](const StringView key_, const engine::color fill_, const Opt<engine::color> border_ = None) {
			const auto p = resolvedPaint(key_, {});
			EXPECT_EQ(p.valueOf<attr::PaintStyle::tint>(), fill_) << key_;
			if (border_.has_value()) {
				EXPECT_EQ(p.valueOf<attr::PaintStyle::borderColor>(), border_.value()) << key_;
				EXPECT_FLOAT_EQ(p.valueOf<attr::PaintStyle::borderWidth>(), 1.F) << key_;
			}
		};

		expectSurface(N::kbd, t.coal.n6);
		expectSurface(N::tooltip, t.coal.n4, t.coal.n6);
		expectSurface(N::chip, t.coal.n4, t.coal.n5);
		expectSurface(N::badge, t.coal.n5);
		expectSurface(N::badgeBad, t.badge.badFill);
		expectSurface(N::badgeWarn, t.badge.warnFill);
		expectSurface(N::badgeOk, t.badge.okFill);
		expectSurface(N::badgeInfo, t.badge.infoFill);
		expectSurface(N::dot, t.coal.n8);
		expectSurface(N::dotOk, t.semantic.success);
		expectSurface(N::dotWarn, t.semantic.warning);
		expectSurface(N::dotBad, t.semantic.danger);
		expectSurface(N::dotInfo, t.frost.v500);
		expectSurface(
			N::noticeWarn,
			editor::ui::withAlpha(t.semantic.warning, t.tint.noticeWarnFill),
			editor::ui::withAlpha(t.semantic.warning, t.tint.noticeWarnBorder)
		);
		expectSurface(
			N::noticeBad,
			editor::ui::withAlpha(t.semantic.danger, t.tint.noticeBadFill),
			editor::ui::withAlpha(t.semantic.danger, t.tint.noticeBadBorder)
		);
		expectSurface(
			N::noticeInfo,
			editor::ui::withAlpha(t.frost.v500, t.tint.noticeInfoFill),
			editor::ui::withAlpha(t.frost.v500, t.tint.noticeInfoBorder)
		);
		expectSurface(N::noticeGrey, t.coal.n4, t.coal.n6);

		const auto on = resolvedPaint(N::chip, states({ InteractiveStateFlagBits::eSelected }));
		EXPECT_EQ(on.valueOf<attr::PaintStyle::tint>(), t.coal.n6);
		EXPECT_EQ(on.valueOf<attr::PaintStyle::borderColor>(), t.coal.n7);
	}

	TEST(EditorTheme, LabelTextColorsCascade) {
		const auto& t = editor::ui::editorTokens;
		using N = uikit::UikitComponentNames;

		EXPECT_EQ(resolvedTextColor(N::cascadeEndText, {}), t.coal.n9);
		EXPECT_EQ(resolvedTextColor(N::cascadeEndText, states({ InteractiveStateFlagBits::eHover })), t.coal.n11);
		EXPECT_EQ(
			resolvedTextColor(N::cascadeEndText, states({ InteractiveStateFlagBits::eDisable })),
			editor::ui::dimmed(t.coal.n9)
		);
		EXPECT_EQ(resolvedTextColor(N::kbdText, {}), t.coal.n11);
		EXPECT_EQ(resolvedTextColor(N::tooltipText, {}), t.coal.n12);
		EXPECT_EQ(resolvedTextColor(N::chipText, {}), t.coal.n10);
		EXPECT_EQ(resolvedTextColor(N::chipText, states({ InteractiveStateFlagBits::eSelected })), t.coal.n12);
		EXPECT_EQ(resolvedTextColor(N::badgeText, {}), t.coal.n10);
		EXPECT_EQ(resolvedTextColor(N::badgeBadText, {}), t.badge.badText);
		EXPECT_EQ(resolvedTextColor(N::badgeWarnText, {}), t.badge.warnText);
		EXPECT_EQ(resolvedTextColor(N::badgeOkText, {}), t.badge.okText);
		EXPECT_EQ(resolvedTextColor(N::badgeInfoText, {}), t.frost.v300);
		EXPECT_EQ(resolvedTextColor(N::noticeWarnText, {}), t.badge.warnText);
		EXPECT_EQ(resolvedTextColor(N::noticeBadText, {}), t.badge.badText);
		EXPECT_EQ(resolvedTextColor(N::noticeInfoText, {}), t.frost.v300);
		EXPECT_EQ(resolvedTextColor(N::noticeGreyText, {}), t.coal.n10);
	}

	TEST(EditorTheme, SegmentTrackAndFocusRing) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		using P = attr::PaintStyle;
		using N = uikit::UikitComponentNames;

		const auto idle = resolvedPaint(N::segment, {});
		EXPECT_EQ(idle.valueOf<P::tint>(), t.coal.n2);
		EXPECT_EQ(idle.valueOf<P::borderColor>(), t.coal.n6);
		EXPECT_EQ(idle.valueOf<P::borderRadius>(), math::fvec4 { 7.F });
		EXPECT_FLOAT_EQ(idle.valueOf<P::ringWidth>(), 0.F);
		EXPECT_FLOAT_EQ(heightOf(N::segment).first.value, 28.F);

		const auto focus = resolvedPaint(N::segment, states({ eFocus }));
		EXPECT_EQ(focus.valueOf<P::tint>(), t.coal.n2);
		EXPECT_EQ(focus.valueOf<P::borderColor>(), t.frost.v500);
		EXPECT_EQ(focus.valueOf<P::ringColor>(), editor::ui::withAlpha(t.frost.v500, 0.18F));
		EXPECT_FLOAT_EQ(focus.valueOf<P::ringWidth>(), 3.F);
	}

	TEST(EditorTheme, SegmentItemSurfacesCascade) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		using P = attr::PaintStyle;
		using N = uikit::UikitComponentNames;

		EXPECT_EQ(resolvedTint(N::segmentItem, {}).w, 0.F);
		EXPECT_EQ(resolvedPaint(N::segmentItem, {}).valueOf<P::borderRadius>(), math::fvec4 { 5.F });
		EXPECT_EQ(resolvedTint(N::segmentItem, states({ eHover })), t.coal.n4);

		const auto dim = resolvedPaint(N::segmentItem, states({ eDisable, eSelected }));
		EXPECT_EQ(dim.valueOf<P::tint>(), editor::ui::withAlpha(t.coal.n6, 0.4F));
		EXPECT_EQ(dim.valueOf<P::borderColor>(), editor::ui::withAlpha(t.coal.n7, 0.4F));

		for (const auto mask : { states({ eSelected }), states({ eSelected, eHover }) }) {
			const auto p = resolvedPaint(N::segmentItem, mask);
			EXPECT_EQ(p.valueOf<P::tint>(), t.coal.n6);
			EXPECT_EQ(p.valueOf<P::borderColor>(), t.coal.n7);
			EXPECT_FLOAT_EQ(p.valueOf<P::borderWidth>(), 1.F);
		}
	}

	TEST(EditorTheme, SegmentTextColorsCascade) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		using N = uikit::UikitComponentNames;

		EXPECT_EQ(resolvedTextColor(N::segmentText, {}), t.coal.n10);
		EXPECT_EQ(resolvedTextColor(N::segmentText, states({ eHover })), t.coal.n11);
		EXPECT_EQ(resolvedTextColor(N::segmentText, states({ eSelected })), t.coal.n12);
		EXPECT_EQ(resolvedTextColor(N::segmentText, states({ eSelected, eHover })), t.coal.n12);
		EXPECT_EQ(resolvedTextColor(N::segmentText, states({ eDisable })), editor::ui::dimmed(t.coal.n10));
		EXPECT_EQ(resolvedTextColor(N::segmentText, states({ eDisable, eSelected })), editor::ui::dimmed(t.coal.n12));
	}

	TEST(EditorTheme, IslandFrame) {
		const auto& t = editor::ui::editorTokens;
		const auto p = resolvedPaint(uikit::UikitComponentNames::island, {});
		EXPECT_EQ(p.valueOf<attr::PaintStyle::tint>(), t.coal.n3);
		EXPECT_EQ(p.valueOf<attr::PaintStyle::borderColor>(), t.coal.n5);
		EXPECT_FLOAT_EQ(p.valueOf<attr::PaintStyle::borderWidth>(), 1.F);
		EXPECT_EQ(p.valueOf<attr::PaintStyle::borderRadius>(), math::fvec4 { 10.F });
	}

	TEST(EditorTheme, TabPillStates) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, {}).w, 0.F);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ eHover })), t.coal.n2);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ eSelected })), t.coal.n4);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ eSelected, eHover })), t.coal.n4);
	}

	TEST(EditorTheme, TabTitleColours) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;

		const auto colorOf = [](const StyleStates states_) {
			auto host = make_sptr<uikit::Surface>();
			for (const auto bit : { eSelected, eHover }) {
				if (states_.unwrap & static_cast<u8>(bit)) { host->setStyleState(bit, true); }
			}

			auto title = make_sptr<uikit::Text>(ReflowClassList { uikit::UikitComponentNames::tabTitle }, nullptr);
			title->stateHost = host;

			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(editor::ui::makeEditorTheme({}));
			auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(title);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);

			return title->getStyleAttributes().valueOf<attr::TextStyle::color>();
		};

		EXPECT_EQ(colorOf({}), t.coal.n9);
		EXPECT_EQ(colorOf(states({ eHover })), t.coal.n11);
		EXPECT_EQ(colorOf(states({ eSelected })), t.coal.n12);
		EXPECT_EQ(colorOf(states({ eSelected, eHover })), t.coal.n12);
	}

	TEST(EditorTheme, ActiveTabIconIsEmber) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		const auto key = editor::ui::EditorUiComponentNames::tabIcon;

		const auto imageTint = [&](const bool selected_) {
			auto host = make_sptr<uikit::Surface>();
			host->setStyleState(eSelected, selected_);

			auto image = make_sptr<uikit::Image>(ReflowClassList { key }, nullptr);
			image->stateHost = host;

			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(editor::ui::makeEditorTheme({}));
			auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(image);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);

			return image->getStyleAttributes().valueOf<attr::ImageStyle::tint>();
		};

		EXPECT_EQ(resolvedTint(key, {}), t.coal.n9);
		EXPECT_EQ(imageTint(false), t.coal.n9);
		EXPECT_EQ(resolvedTint(key, states({ eSelected })), t.ember.v400);
		EXPECT_EQ(imageTint(true), t.ember.v400);
	}

	TEST(EditorIcon, NullGuidGivesPlaceholderSurface) {
		const auto host = make_sptr<uikit::Surface>();
		const auto icon = editor::ui::makeIcon("panel.viewport"sv, editor::ui::EditorUiComponentNames::tabIcon, *host);

		const auto surface = Cast<uikit::Surface>(icon);
		ASSERT_NE(surface, nullptr);
		EXPECT_EQ(surface->component, editor::ui::EditorUiComponentNames::tabIcon);
		EXPECT_EQ(surface->stateHost.get(), host.get());

		const auto unknown = editor::ui::makeIcon("no.such-icon"sv, editor::ui::EditorUiComponentNames::tabIcon, *host);
		EXPECT_NE(Cast<uikit::Surface>(unknown), nullptr);
	}

	TEST(EditorTheme, ThemeHasNoLegacyEntries) {
		const auto theme = editor::ui::makeEditorTheme({});
		EXPECT_TRUE(theme._paintStyles.empty()) << "legacy paint styles";
		EXPECT_TRUE(theme._textStyles.empty()) << "legacy text styles";
		EXPECT_TRUE(theme._imageStyles.empty()) << "legacy image styles";
	}

	TEST(EditorTheme, ButtonVariantStates) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		const auto& n = t.coal;
		const auto clear = editor::ui::withAlpha(n.n0, 0.F);

		const auto table = std::array {
			ButtonExpectation { uikit::ButtonVariant::eSecondary, n.n5, n.n6, n.n6, n.n5, n.n11, n.n12 },
			ButtonExpectation {
				uikit::ButtonVariant::ePrimary, editor::ui::withAlpha(t.ember.v500, 0.13F), editor::ui::withAlpha(t.ember.v500, 0.45F),
				editor::ui::withAlpha(t.ember.v500, 0.20F), editor::ui::withAlpha(t.ember.v600, 0.20F), t.ember.v300, t.ember.v300
			},
			ButtonExpectation {
				uikit::ButtonVariant::eDestructive, editor::ui::withAlpha(t.semantic.danger, 0.08F),
				editor::ui::withAlpha(t.semantic.danger, 0.35F), editor::ui::withAlpha(t.semantic.danger, 0.14F),
				editor::ui::withAlpha(t.semantic.danger, 0.10F), t.semantic.dangerText, t.semantic.dangerText
			},
			ButtonExpectation { uikit::ButtonVariant::eGhost, clear, clear, n.n6, n.n5, n.n10, n.n12 }
		};

		for (const auto& row : table) {
			for (const auto size : { uikit::ButtonSize::eDefault, uikit::ButtonSize::eSmall }) {
				const auto keys = uikit::buttonKeys(row.variant, size);
				const auto isGhost = row.variant == uikit::ButtonVariant::eGhost;
				const auto dim = [](const engine::color c_) { return editor::ui::dimmed(c_); };

				EXPECT_EQ(resolvedTint(keys.surface, {}), row.fill) << keys.surface;
				EXPECT_EQ(resolvedTint(keys.surface, states({ eHover })), row.hover) << keys.surface;
				EXPECT_EQ(resolvedTint(keys.surface, states({ ePress })), row.press) << keys.surface;
				EXPECT_EQ(resolvedTint(keys.surface, states({ eHover, ePress })), row.press) << keys.surface;
				EXPECT_EQ(
					resolvedPaint(keys.surface, states({ eFocus })).valueOf<attr::PaintStyle::borderColor>(), t.frost.v500
				) << keys.surface;

				const auto disabled = resolvedPaint(keys.surface, states({ eDisable, eHover, ePress }));
				EXPECT_EQ(disabled.valueOf<attr::PaintStyle::tint>(), dim(row.fill)) << keys.surface;
				EXPECT_EQ(disabled.valueOf<attr::PaintStyle::borderColor>(), isGhost ? row.border : dim(row.border)) << keys.surface;

				EXPECT_EQ(resolvedTextColor(keys.text, {}), row.text) << keys.text;
				EXPECT_EQ(resolvedTextColor(keys.text, states({ eHover })), row.textHover) << keys.text;
				EXPECT_EQ(resolvedTextColor(keys.text, states({ eDisable, eHover })), dim(row.text)) << keys.text;

				const auto theme = editor::ui::makeEditorTheme({});
				EXPECT_NE(theme.getComponentStyle(keys.surface), None) << keys.surface;
				EXPECT_NE(theme.getComponentStyle(keys.text), None) << keys.text;
			}
		}
	}

	TEST(EditorTheme, IconButtonStates) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		const auto& n = t.coal;
		const auto clear = editor::ui::withAlpha(n.n0, 0.F);
		const auto surface = uikit::UikitComponentNames::islandAction;
		const auto glyph = editor::ui::EditorUiComponentNames::iconButtonGlyph;

		EXPECT_EQ(resolvedTint(surface, {}), clear);
		EXPECT_EQ(resolvedTint(surface, states({ eHover })), n.n5);
		EXPECT_EQ(resolvedTint(surface, states({ eHover, ePress })), n.n4);
		EXPECT_EQ(resolvedTint(surface, states({ eSelected })), t.frost.v800);
		EXPECT_EQ(resolvedTint(surface, states({ eSelected, eHover })), t.frost.v800);
		EXPECT_EQ(resolvedTint(surface, states({ eSelected, eHover, ePress })), t.frost.v800);
		EXPECT_EQ(resolvedTint(surface, states({ eSelected, eDisable })), editor::ui::dimmed(t.frost.v800));
		EXPECT_EQ(resolvedPaint(surface, states({ eFocus })).valueOf<attr::PaintStyle::borderColor>(), t.frost.v500);
		EXPECT_EQ(resolvedTint(surface, states({ eSelected, eFocus })), t.frost.v800);
		EXPECT_EQ(
			resolvedPaint(surface, states({ eSelected, eFocus })).valueOf<attr::PaintStyle::borderColor>(),
			t.frost.v500
		);
		EXPECT_EQ(resolvedTint(surface, states({ eDisable })), editor::ui::dimmed(clear));
		EXPECT_EQ(resolvedTint(surface, states({ eDisable, eHover })), editor::ui::dimmed(clear));
		EXPECT_EQ(resolvedTint(surface, states({ eSelected, eHover, eDisable })), editor::ui::dimmed(t.frost.v800));

		EXPECT_EQ(resolvedTint(glyph, {}), n.n9);
		EXPECT_EQ(resolvedTint(glyph, states({ eHover })), n.n11);
		EXPECT_EQ(resolvedTint(glyph, states({ eSelected })), t.frost.v500);
		EXPECT_EQ(resolvedTint(glyph, states({ eSelected, eHover, ePress })), t.frost.v500);
		EXPECT_EQ(resolvedTint(glyph, states({ eDisable, eHover })), editor::ui::dimmed(n.n9));
		EXPECT_EQ(resolvedTint(glyph, states({ eSelected, eDisable })), editor::ui::dimmed(t.frost.v500));
		EXPECT_EQ(resolvedTint(glyph, states({ eSelected, eHover, eDisable })), editor::ui::dimmed(t.frost.v500));
	}

	TEST(EditorTheme, ClickChipStates) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		const auto& n = t.coal;
		const auto surface = editor::ui::EditorUiComponentNames::clickChip;
		const auto text = editor::ui::EditorUiComponentNames::clickChipText;
		const auto icon = editor::ui::EditorUiComponentNames::clickChipIcon;
		const auto border = [&](ref<const StyleStates> states_) {
			return resolvedPaint(surface, states_).valueOf<attr::PaintStyle::borderColor>();
		};

		EXPECT_EQ(resolvedTint(surface, {}), n.n4);
		EXPECT_EQ(border({}), n.n5);
		EXPECT_EQ(resolvedTint(surface, states({ eHover })), n.n5);
		EXPECT_EQ(resolvedTint(surface, states({ eSelected })), n.n6);
		EXPECT_EQ(resolvedTint(surface, states({ eSelected, eHover, ePress })), n.n6);
		EXPECT_EQ(border(states({ eSelected, eHover })), n.n7);
		EXPECT_EQ(border(states({ eFocus })), t.frost.v500);
		EXPECT_EQ(border(states({ eSelected, eHover, eFocus })), t.frost.v500);
		EXPECT_EQ(resolvedTint(surface, states({ eDisable, eHover })), editor::ui::dimmed(n.n4));
		EXPECT_EQ(resolvedTint(surface, states({ eSelected, eDisable })), editor::ui::dimmed(n.n6));

		EXPECT_EQ(resolvedTextColor(text, {}), n.n10);
		EXPECT_EQ(resolvedTextColor(text, states({ eHover })), n.n10);
		EXPECT_EQ(resolvedTextColor(text, states({ eSelected, eHover })), n.n12);
		EXPECT_EQ(resolvedTextColor(text, states({ eDisable, eHover })), editor::ui::dimmed(n.n10));
		EXPECT_EQ(resolvedTextColor(text, states({ eSelected, eDisable })), editor::ui::dimmed(n.n12));

		EXPECT_EQ(resolvedTint(surface, states({ eSelected, eHover, eDisable })), editor::ui::dimmed(n.n6));
		EXPECT_EQ(border(states({ eSelected, eHover, eDisable })), editor::ui::dimmed(n.n7));
		EXPECT_EQ(resolvedTextColor(text, states({ eSelected, eHover, eDisable })), editor::ui::dimmed(n.n12));

		EXPECT_EQ(resolvedTint(icon, {}), n.n10);
		EXPECT_EQ(resolvedTint(icon, states({ eHover })), n.n10);
		EXPECT_EQ(resolvedTint(icon, states({ eSelected })), n.n12);
		EXPECT_EQ(resolvedTint(icon, states({ eSelected, eHover })), n.n12);
		EXPECT_EQ(resolvedTint(icon, states({ eDisable, eHover })), editor::ui::dimmed(n.n10));
		EXPECT_EQ(resolvedTint(icon, states({ eSelected, eHover, eDisable })), editor::ui::dimmed(n.n12));
	}

	TEST(EditorTheme, PrimaryPressIsOneEmberStepDarker) {
		const auto& t = editor::ui::editorTokens;
		const auto press = resolvedTint(uikit::UikitComponentNames::primaryButton, states({ InteractiveStateFlagBits::ePress }));
		EXPECT_EQ(press, editor::ui::withAlpha(t.ember.v600, 0.20F));
		EXPECT_NE(press, editor::ui::withAlpha(t.ember.v500, 0.20F));
	}

	TEST(EditorTheme, CheckboxBoxStates) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		using P = attr::PaintStyle;
		using N = uikit::UikitComponentNames;

		const auto lamp = resolvedPaint(N::checkboxLamp, {});
		EXPECT_EQ(lamp.valueOf<P::tint>(), t.coal.n2);
		EXPECT_EQ(lamp.valueOf<P::borderColor>(), t.coal.n7);
		EXPECT_EQ(lamp.valueOf<P::borderRadius>(), math::fvec4 { 4.F });
		EXPECT_EQ(resolvedPaint(N::checkboxLamp, states({ ePress })).valueOf<P::borderColor>(), t.coal.n8);
		EXPECT_EQ(resolvedPaint(N::checkboxLamp, states({ eHover, ePress })).valueOf<P::borderColor>(), t.coal.n8);
		EXPECT_EQ(resolvedPaint(N::checkboxLamp, states({ eSelected, ePress })).valueOf<P::borderColor>(), t.frost.v600);
		EXPECT_EQ(resolvedPaint(N::checkboxLamp, states({ eSelected, eHover, ePress })).valueOf<P::borderColor>(), t.frost.v600);
		EXPECT_EQ(resolvedPaint(N::checkboxLamp, states({ eHover })).valueOf<P::borderColor>(), t.coal.n9);
		EXPECT_EQ(resolvedPaint(N::checkboxLamp, states({ eSelected })).valueOf<P::borderColor>(), t.frost.v600);
		EXPECT_EQ(resolvedPaint(N::checkboxLamp, states({ eSelected, eHover })).valueOf<P::borderColor>(), t.frost.v500);

		const auto focus = resolvedPaint(N::checkboxLamp, states({ eFocus }));
		EXPECT_EQ(focus.valueOf<P::ringColor>(), t.frost.v500);
		EXPECT_FLOAT_EQ(focus.valueOf<P::ringWidth>(), 1.5F);

		const auto disabled = resolvedPaint(N::checkboxLamp, states({ eDisable }));
		EXPECT_EQ(disabled.valueOf<P::tint>(), editor::ui::dimmed(t.coal.n2));
		EXPECT_EQ(disabled.valueOf<P::borderColor>(), editor::ui::dimmed(t.coal.n7));

		const auto tick = resolvedPaint(N::checkboxTick, states({ eSelected }));
		EXPECT_EQ(tick.valueOf<P::tint>(), t.coal.n6);
		EXPECT_EQ(tick.valueOf<P::borderColor>(), t.coal.n8);
		const auto tickHover = resolvedPaint(N::checkboxTick, states({ eSelected, eHover }));
		EXPECT_EQ(tickHover.valueOf<P::tint>(), t.coal.n7);
		EXPECT_EQ(tickHover.valueOf<P::borderColor>(), t.coal.n8);
		const auto tickPress = resolvedPaint(N::checkboxTick, states({ eSelected, eHover, ePress }));
		EXPECT_EQ(tickPress.valueOf<P::tint>(), t.coal.n6);
		EXPECT_EQ(tickPress.valueOf<P::borderColor>(), t.coal.n7);
		EXPECT_EQ(resolvedPaint(N::checkboxTick, states({ ePress })).valueOf<P::borderColor>(), t.coal.n8);

		EXPECT_EQ(resolvedTextColor(N::checkboxText, {}), t.coal.n11);
		EXPECT_EQ(resolvedTextColor(N::checkboxText, states({ eDisable })), editor::ui::dimmed(t.coal.n11));
	}

	TEST(EditorTheme, CheckboxGlyphsAndToggleCascade) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		using P = attr::PaintStyle;
		using N = uikit::UikitComponentNames;

		EXPECT_EQ(resolvedPaint(N::checkboxLampOn, {}).valueOf<P::tint>(), t.frost.v500);
		EXPECT_EQ(resolvedPaint(N::checkboxLampOn, {}).valueOf<P::borderRadius>(), math::fvec4 { 2.F });
		EXPECT_EQ(resolvedPaint(N::checkboxMixed, {}).valueOf<P::borderRadius>(), math::fvec4 { 1.F });
		EXPECT_EQ(resolvedPaint(N::checkboxTickOn, {}).valueOf<P::tint>(), t.frost.v200);
		EXPECT_EQ(resolvedPaint(N::checkboxLampOn, states({ eDisable })).valueOf<P::tint>(), editor::ui::dimmed(t.frost.v500));

		const auto glyphSize = [](const StringView key_) {
			const auto box = boxOf(key_);
			return std::pair { box.minWidth.value, box.minHeight.value };
		};
		EXPECT_EQ(glyphSize(N::checkboxGlyphOff), (std::pair { 0.F, 0.F }));
		EXPECT_EQ(glyphSize(N::checkboxLampOn), (std::pair { 8.F, 8.F }));
		EXPECT_EQ(glyphSize(N::checkboxMixed), (std::pair { 10.F, 2.F }));
		EXPECT_EQ(glyphSize(N::checkboxTickOn), (std::pair { 10.F, 10.F }));
		EXPECT_EQ(glyphSize(N::toggleTrack), (std::pair { 30.F, 16.F }));
		EXPECT_EQ(glyphSize(N::toggleKnob), (std::pair { 12.F, 12.F }));

		EXPECT_EQ(resolvedPaint(N::toggleTrack, {}).valueOf<P::tint>(), t.coal.n6);
		EXPECT_EQ(resolvedPaint(N::toggleTrack, states({ eSelected })).valueOf<P::tint>(), t.frost.v700);
		EXPECT_EQ(resolvedPaint(N::toggleTrack, {}).valueOf<P::borderRadius>(), math::fvec4 { 8.F });
		const auto focus = resolvedPaint(N::toggleTrack, states({ eFocus }));
		EXPECT_EQ(focus.valueOf<P::ringColor>(), editor::ui::withAlpha(t.frost.v500, 0.18F));
		EXPECT_FLOAT_EQ(focus.valueOf<P::ringWidth>(), 3.F);
		EXPECT_EQ(resolvedPaint(N::toggleTrack, states({ eDisable })).valueOf<P::tint>(), editor::ui::dimmed(t.coal.n6));

		EXPECT_EQ(resolvedPaint(N::toggleKnob, {}).valueOf<P::tint>(), t.coal.n10);
		EXPECT_EQ(resolvedPaint(N::toggleKnob, states({ eSelected })).valueOf<P::tint>(), t.frost.v500);
		EXPECT_EQ(resolvedPaint(N::toggleKnob, {}).valueOf<P::borderRadius>(), math::fvec4 { 6.F });
	}

	TEST(EditorTheme, FieldMixedTextIsMutedFieldText) {
		using N = uikit::UikitComponentNames;
		const auto& t = editor::ui::editorTokens;

		const auto style = resolvedText(N::fieldMixedText, {});
		EXPECT_EQ(style.valueOf<attr::TextStyle::color>(), t.coal.n9);
		EXPECT_FLOAT_EQ(style.valueOf<attr::TextStyle::fontSize>(), 13.F);
		EXPECT_EQ(style.valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::end);
		EXPECT_EQ(style.valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
		EXPECT_EQ(style.valueOf<attr::TextStyle::caretColor>(), t.frost.v500);
		EXPECT_EQ(resolvedTextColor(N::fieldMixedText, states({ InteractiveStateFlagBits::eDisable })), editor::ui::dimmed(t.coal.n9));
	}

	TEST(EditorTheme, FieldLabelTextBrightensWhenSelected) {
		using N = uikit::UikitComponentNames;
		const auto& t = editor::ui::editorTokens;

		const auto style = resolvedText(N::fieldLabelText, {});
		EXPECT_EQ(style.valueOf<attr::TextStyle::color>(), t.coal.n10);
		EXPECT_FLOAT_EQ(style.valueOf<attr::TextStyle::fontSize>(), 13.F);
		EXPECT_EQ(style.valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::end);
		EXPECT_EQ(style.valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
		EXPECT_EQ(resolvedTextColor(N::fieldLabelText, states({ InteractiveStateFlagBits::eSelected })), t.coal.n12);

		// Room for descenders, the same above so that the label stays centred
		const auto padding = boxOf(N::fieldLabelText).padding;
		EXPECT_FLOAT_EQ(padding.y, 2.F);
		EXPECT_FLOAT_EQ(padding.w, 2.F);
		EXPECT_FLOAT_EQ(boxOf(N::fieldRowMessage).padding.w, 2.F);
	}

	TEST(EditorTheme, FieldChangedDotAndLabelGap) {
		using N = uikit::UikitComponentNames;
		using P = attr::PaintStyle;

		const auto dot = resolvedPaint(N::fieldChangedDot, {});
		EXPECT_EQ(dot.valueOf<P::tint>(), editor::ui::editorTokens.frost.v500);
		EXPECT_EQ(dot.valueOf<P::borderRadius>(), math::fvec4 { 2.5F });

		const auto dotBox = boxOf(N::fieldChangedDot);
		EXPECT_FLOAT_EQ(dotBox.minWidth.value, 5.F);
		EXPECT_FLOAT_EQ(dotBox.maxWidth.value, 5.F);
		EXPECT_FLOAT_EQ(dotBox.minHeight.value, 5.F);
		EXPECT_FLOAT_EQ(dotBox.maxHeight.value, 5.F);

		const auto gapBox = boxOf(N::fieldLabelGap);
		EXPECT_FLOAT_EQ(gapBox.minWidth.value, 5.F);
		EXPECT_FLOAT_EQ(gapBox.maxWidth.value, 5.F);
	}

	TEST(EditorTheme, FieldResetStaysClearWhileDisabled) {
		using enum InteractiveStateFlagBits;
		using N = uikit::UikitComponentNames;
		using P = attr::PaintStyle;
		const auto& n = editor::ui::editorTokens.coal;

		EXPECT_FLOAT_EQ(resolvedTint(N::fieldReset, {}).a, 0.F);
		EXPECT_EQ(resolvedPaint(N::fieldReset, {}).valueOf<P::borderRadius>(), math::fvec4 { 4.F });
		EXPECT_EQ(resolvedTint(N::fieldReset, states({ eHover })), n.n5);
		EXPECT_EQ(resolvedTextColor(N::fieldResetText, {}), n.n9);
		EXPECT_EQ(resolvedTextColor(N::fieldResetText, states({ eHover })), n.n12);

		for (const auto mask : { states({ eDisable }), states({ eDisable, eHover }), states({ eDisable, eSelected }), states({ eDisable, eHover, eSelected }) }) {
			EXPECT_FLOAT_EQ(resolvedTint(N::fieldReset, mask).a, 0.F) << static_cast<u32>(mask.unwrap);
			EXPECT_FLOAT_EQ(resolvedTextColor(N::fieldResetText, mask).a, 0.F) << static_cast<u32>(mask.unwrap);
		}
	}

	TEST(EditorTheme, FieldResetTextBox) {
		const auto text = make_sptr<uikit::Text>(ReflowClassList { uikit::UikitComponentNames::fieldResetText }, nullptr);
		mountThemed(text);

		const auto& style = text->getStyleAttributes();
		EXPECT_FLOAT_EQ(style.valueOf<attr::TextStyle::fontSize>(), 11.F);
		EXPECT_EQ(style.valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);

		const auto padding = text->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
		EXPECT_FLOAT_EQ(padding.x, 3.F);
		EXPECT_FLOAT_EQ(padding.y, 0.F);
		EXPECT_FLOAT_EQ(padding.z, 3.F);
		EXPECT_FLOAT_EQ(padding.w, 0.F);
	}

	TEST(EditorTheme, AxisTabsUseTheAxisColours) {
		const auto& t = editor::ui::editorTokens;
		using Names = uikit::UikitComponentNames;

		EXPECT_EQ(resolvedTint(Names::vectorTabX, {}), editor::ui::withAlpha(t.axis.x, 0.18F));
		EXPECT_EQ(resolvedTint(Names::vectorTabY, {}), editor::ui::withAlpha(t.axis.y, 0.18F));
		EXPECT_EQ(resolvedTint(Names::vectorTabZ, {}), editor::ui::withAlpha(t.axis.z, 0.18F));
		EXPECT_EQ(resolvedTextColor(Names::vectorTabText, {}), t.coal.n12);

		const auto inner = t.radius.field - t.size.border;
		EXPECT_EQ(
			resolvedPaint(Names::vectorTabX, {}).valueOf<attr::PaintStyle::borderRadius>(),
			(math::fvec4 { inner, 0.F, 0.F, inner })
		);

		// The tab keeps inside the field border.
		auto tab = make_sptr<uikit::Surface>();
		tab->component = String { Names::vectorTab };
		mountThemed(tab);
		const auto padding = tab->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
		EXPECT_EQ(padding.x, t.size.border);
		EXPECT_EQ(padding.y, t.size.border);
		EXPECT_EQ(padding.z, 0.F);
		EXPECT_EQ(padding.w, t.size.border);
	}

	TEST(EditorTheme, LinkIconShowsTheState) {
		const auto& t = editor::ui::editorTokens;
		const auto key = uikit::UikitComponentNames::vectorLinkIcon;

		EXPECT_EQ(resolvedTint(key, {}), t.coal.n9);
		EXPECT_EQ(resolvedTint(key, states({ InteractiveStateFlagBits::eSelected })), t.frost.v400);
	}

	TEST(EditorTheme, ColourPickerNamesResolve) {
		using N = uikit::UikitComponentNames;
		const auto& t = editor::ui::editorTokens;

		const auto picker = resolvedPaint(N::colorPicker, {});
		EXPECT_EQ(picker.valueOf<attr::PaintStyle::tint>(), t.coal.n4);
		EXPECT_EQ(picker.valueOf<attr::PaintStyle::borderColor>(), t.coal.n6);
		EXPECT_FLOAT_EQ(boxOf(N::colorPicker).minWidth.value, 250.F);

		for (const auto& [name, side] : { std::pair { N::colorPickerTabs, 13.F },
			std::pair { N::colorPickerInset, 13.F },
			std::pair { N::colorPickerRingInset, 10.F } }) {
			const auto box = boxOf(name);
			EXPECT_FLOAT_EQ(box.minWidth.value, 250.F) << name;
			EXPECT_FLOAT_EQ(box.padding.x, side) << name;
			EXPECT_FLOAT_EQ(box.padding.z, side) << name;
		}
		EXPECT_FLOAT_EQ(boxOf(N::colorPickerTabs).padding.y, 13.F);
		EXPECT_FLOAT_EQ(boxOf(N::colorPickerNumbersInset).minWidth.value, 250.F);
		EXPECT_FLOAT_EQ(boxOf(N::colorPickerNumbersInset).padding.x, 13.F);
		EXPECT_FLOAT_EQ(boxOf(N::colorPickerNumbersInset).padding.z, 5.F);
		EXPECT_EQ(picker.valueOf<attr::PaintStyle::borderRadius>(), math::fvec4 { t.radius.popup });
		EXPECT_FLOAT_EQ(boxOf(N::colorPickerLabel).minWidth.value, 9.F);

		EXPECT_FLOAT_EQ(boxOf(N::colorPickerPage).minHeight.value, 213.F);
		EXPECT_FLOAT_EQ(boxOf(N::colorPickerKelvin).minWidth.value, 76.F);
		EXPECT_FLOAT_EQ(boxOf(N::colorPickerEyedropper).minWidth.value, 26.F);
		EXPECT_FLOAT_EQ(boxOf(N::colorPickerEyedropper).minHeight.value, 26.F);

		for (const auto& [name, height] :
			{ std::pair { N::colorPickerGapTabs, 10.F }, std::pair { N::colorPickerGapRows, 7.F },
			std::pair { N::colorPickerGapBar, 5.F }, std::pair { N::colorPickerGapCaption, 1.F },
			std::pair { N::colorPickerGapNumbers, 2.F }, std::pair { N::colorPickerGapSliders, 2.F },
			std::pair { N::colorPickerGapSwatches, 4.F }, std::pair { N::colorPickerGapRecent, 7.F },
			std::pair { N::colorPickerGapRecents, 6.F }, std::pair { N::colorPickerGapBottom, 13.F } }) {
			EXPECT_FLOAT_EQ(boxOf(name).minHeight.value, height) << name;
		}

		for (const auto& [name, width] :
			{ std::pair { N::colorPickerGapRing, 3.F }, std::pair { N::colorPickerGapBesideRing, 5.F },
			std::pair { N::colorPickerGapBetweenRings, 2.F }, std::pair { N::colorPickerGapBeside, 5.F } }) {
			EXPECT_FLOAT_EQ(boxOf(name).minWidth.value, width) << name;
		}

		for (const auto name : { N::colorPickerCaption, N::colorPickerLabel }) {
			EXPECT_EQ(resolvedTextColor(name, {}), t.coal.n8) << name;
		}
	}

	TEST(EditorTheme, DirectionGlobeStates) {
		using P = attr::PaintStyle;
		using N = uikit::UikitComponentNames;
		using enum InteractiveStateFlagBits;

		const auto& t = editor::ui::editorTokens;
		const auto& n = t.coal;
		const auto& sz = t.size;

		const auto paint = [](const StringView component_, const StyleStates states_) {
			return resolvedPaint(component_, states_);
		};
		const auto border = [&paint](const StringView component_, const StyleStates states_) {
			return paint(component_, states_).valueOf<P::borderColor>();
		};

		const auto face = N::directionGlobeFace;
		EXPECT_EQ(resolvedTint(face, {}), n.n2);
		EXPECT_EQ(border(face, {}), n.n7);
		EXPECT_EQ(border(face, states({ eHover })), n.n9);
		EXPECT_EQ(paint(face, states({ eFocus })).valueOf<P::ringColor>(), t.frost.v500);
		EXPECT_FLOAT_EQ(paint(face, states({ eFocus })).valueOf<P::ringWidth>(), sz.sliderHandleRing);
		EXPECT_FLOAT_EQ(paint(face, states({ eFocus, eDisable })).valueOf<P::ringWidth>(), 0.F);
		for (const auto state : { states({}), states({ eHover }), states({ eFocus }), states({ eDisable }) }) {
			EXPECT_FLOAT_EQ(paint(face, state).valueOf<P::borderWidth>(), sz.border);
			EXPECT_FLOAT_EQ(paint(face, state).valueOf<P::borderRadius>().x, sz.globeFace * 0.5F);
		}

		EXPECT_EQ(border(N::directionGlobeGrid, {}), n.n6);
		EXPECT_EQ(border(N::directionGlobeNeedle, {}), t.semantic.warning);
		EXPECT_EQ(resolvedTint(N::directionGlobeDot, {}), t.semantic.warning);
		EXPECT_NE(border(N::directionGlobeNeedleBack, {}), t.semantic.warning);
		EXPECT_EQ(resolvedTint(N::directionGlobeDotBack, {}), border(N::directionGlobeNeedleBack, {}));
		EXPECT_FLOAT_EQ(resolvedTint(N::directionGlobeDotMixed, {}).a, 0.F);
		EXPECT_EQ(border(N::directionGlobeDotMixed, {}), n.n12);
		EXPECT_EQ(resolvedTextColor(N::directionGlobeLabel, {}), n.n8);

		// Back and disabled are colours of their own, not translucent ones
		EXPECT_FLOAT_EQ(border(N::directionGlobeNeedleBack, {}).a, 255.F);
		EXPECT_FLOAT_EQ(resolvedTint(N::directionGlobeDotBack, {}).a, 255.F);
		for (const auto name : { face, N::directionGlobeGrid, N::directionGlobeNeedle,
			N::directionGlobeNeedleBack, N::directionGlobeDotMixed }) {
			const auto locked = border(name, states({ eDisable }));
			EXPECT_NE(locked, border(name, {})) << name;
			EXPECT_FLOAT_EQ(locked.a, 255.F) << name;
		}
		for (const auto name : { N::directionGlobeDot, N::directionGlobeDotBack }) {
			const auto locked = resolvedTint(name, states({ eDisable }));
			EXPECT_NE(locked, resolvedTint(name, {})) << name;
			EXPECT_FLOAT_EQ(locked.a, 255.F) << name;
		}

		EXPECT_FLOAT_EQ(boxOf(N::directionGlobe).minWidth.value, sz.globe);
		EXPECT_FLOAT_EQ(boxOf(N::directionGlobe).maxHeight.value, sz.globe);
		EXPECT_FLOAT_EQ(boxOf(face).minWidth.value, sz.globeFace);
		for (const auto name : { N::directionGlobeDot, N::directionGlobeDotBack, N::directionGlobeDotMixed }) {
			EXPECT_FLOAT_EQ(boxOf(name).minWidth.value, sz.globeDot) << name;
		}
		EXPECT_FLOAT_EQ(paint(N::directionGlobeGrid, {}).valueOf<P::borderWidth>(), sz.globeLine);
		EXPECT_FLOAT_EQ(paint(N::directionGlobeNeedle, {}).valueOf<P::borderWidth>(), sz.globeNeedle);

		// The ring of the face and the dot at its edge stay inside the box
		EXPECT_LE(2.F * (sz.globeFace * 0.5F + sz.sliderHandleRing), sz.globe);
		EXPECT_LE(sz.globeFace + sz.globeDot, sz.globe);
	}

	TEST(EditorTheme, DirectionFieldKeepsRoomForItsRings) {

		const auto& sz = editor::ui::editorTokens.size;
		const auto gap = boxOf(uikit::UikitComponentNames::directionGap);

		EXPECT_FLOAT_EQ(gap.minWidth.value + sz.fieldRingSpace, sz.globeGap);
	}

	TEST(EditorTheme, DirectionNumberLabelDimsWithItsNumber) {

		const auto& t = editor::ui::editorTokens;
		const auto field = uikit::makeDirectionField();

		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(editor::ui::makeEditorTheme({}));
		auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(field);
		provider->setProviderThemes(::hg::move(themes));

		const auto label = Cast<uikit::Text>(findText(field->number(0u), "Azimuth"));
		ASSERT_NE(label, nullptr);

		const auto colorNow = [&] {
			provider->cascadeContextChange(false);
			return label->getStyleAttributes().valueOf<attr::TextStyle::color>();
		};
		EXPECT_EQ(colorNow(), t.coal.n9);

		field->disable();
		EXPECT_NE(colorNow(), t.coal.n9);

		field->enable();
		EXPECT_EQ(colorNow(), t.coal.n9);
	}
}
