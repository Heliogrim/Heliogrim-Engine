#include "pch.h"

/**/

#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>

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
				InteractiveStateFlagBits::eFocus, InteractiveStateFlagBits::ePress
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

		[[nodiscard]] StyleStates states(const std::initializer_list<InteractiveStateFlagBits> bits_) {
			auto result = StyleStates {};
			for (const auto bit : bits_) {
				result = result | StyleStates { bit };
			}

			return result;
		}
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

	TEST(EditorTheme, PressAndSelectionWinOverHover) {
		const auto& t = editor::ui::editorTokens;
		using enum InteractiveStateFlagBits;
		EXPECT_EQ(resolvedTint(editor::ui::EditorUiComponentNames::menuItem, states({ eHover, ePress })), t.coal.n4);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::button, states({ eHover, ePress })), t.coal.n5);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::treeRow, states({ eSelected, eHover })), t.frost.v800);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ eSelected, eHover })), t.coal.n4);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::button, states({ eFocus, eHover })), t.coal.n6);

		const auto focusedSelectedButton = resolvedPaint(uikit::UikitComponentNames::button, states({ eFocus, eSelected }));
		EXPECT_EQ(focusedSelectedButton.valueOf<attr::PaintStyle::tint>(), t.frost.v800);
		EXPECT_EQ(focusedSelectedButton.valueOf<attr::PaintStyle::borderColor>(), t.frost.v500);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::tab, states({ eFocus, eSelected })), t.coal.n4);
		EXPECT_EQ(resolvedTint(uikit::UikitComponentNames::treeRow, states({ eFocus, eSelected })), t.frost.v800);
	}

	TEST(EditorTheme, BorderedStylesAreOpaque) {
		using enum InteractiveStateFlagBits;
		constexpr auto keys = std::array {
			uikit::UikitComponentNames::tabStack, uikit::UikitComponentNames::tab, uikit::UikitComponentNames::edgeStrip, editor::ui::EditorUiComponentNames::statusFooter, editor::ui::EditorUiComponentNames::panelPlaceholder, uikit::UikitComponentNames::dialogScrim,
			uikit::UikitComponentNames::dialogCard, editor::ui::EditorUiComponentNames::popover, uikit::UikitComponentNames::notificationHistory, editor::ui::EditorUiComponentNames::tooltip, uikit::UikitComponentNames::toastInfo, uikit::UikitComponentNames::toastSuccess,
			uikit::UikitComponentNames::toastWarning, uikit::UikitComponentNames::toastError, uikit::UikitComponentNames::button, uikit::UikitComponentNames::ghostButton, editor::ui::EditorUiComponentNames::menuItem, uikit::UikitComponentNames::treeRow,
			editor::ui::EditorUiComponentNames::assetTile, "[Card] > background"sv, "[Menu] > background"sv, "[Input] > background"sv,
			uikit::UikitComponentNames::toastInfoIcon, uikit::UikitComponentNames::toastSuccessIcon, uikit::UikitComponentNames::toastWarningIcon, uikit::UikitComponentNames::toastErrorIcon, "[Paint]"sv,
			"[AssetBrowser]"sv, "[SceneHierarchy]"sv, "[PropertySectionHeader]"sv, "[MenuSpacer] > line"sv,
			"[DropMarkers]"sv
		};
		const std::array combos {
			states({}), states({ eHover }), states({ ePress }), states({ eSelected }), states({ eFocus }),
			states({ eSelected, eHover }), states({ eSelected, eFocus }), states({ eHover, eFocus })
		};
		for (const auto key : keys) {
			for (const auto combo : combos) {
				const auto p = resolvedPaint(key, combo);
				if (p.valueOf<attr::PaintStyle::borderWidth>() > 0.F) {
					EXPECT_FLOAT_EQ(p.valueOf<attr::PaintStyle::tint>().w, 255.F) << key;
				}
			}
		}
	}

	TEST(EditorTheme, EveryShellComponentIsRegistered) {
		const auto theme = editor::ui::makeEditorTheme({});
		for (const auto key : std::array {
			     uikit::UikitComponentNames::tabStack, uikit::UikitComponentNames::tab, uikit::UikitComponentNames::edgeStrip, editor::ui::EditorUiComponentNames::statusFooter, editor::ui::EditorUiComponentNames::panelPlaceholder, uikit::UikitComponentNames::dialogScrim,
			     uikit::UikitComponentNames::dialogCard, editor::ui::EditorUiComponentNames::popover, uikit::UikitComponentNames::notificationHistory, editor::ui::EditorUiComponentNames::tooltip, uikit::UikitComponentNames::toastInfo, uikit::UikitComponentNames::toastSuccess,
			     uikit::UikitComponentNames::toastWarning, uikit::UikitComponentNames::toastError, uikit::UikitComponentNames::toastInfoIcon, uikit::UikitComponentNames::toastSuccessIcon,
			     uikit::UikitComponentNames::toastWarningIcon, uikit::UikitComponentNames::toastErrorIcon, uikit::UikitComponentNames::button, uikit::UikitComponentNames::ghostButton, editor::ui::EditorUiComponentNames::menuItem,
			     uikit::UikitComponentNames::treeRow, editor::ui::EditorUiComponentNames::assetTile, "[Card] > background"sv, "[Menu] > background"sv,
			     "[Input] > background"sv, "[MenuSpacer] > line"sv, "[DropMarkers]"sv, editor::ui::EditorUiComponentNames::viewportStat
		     }) {
			EXPECT_NE(theme.getComponentStyle(key), None) << key;
		}
	}

	TEST(EditorTheme, ThemeHasNoLegacyEntries) {
		const auto theme = editor::ui::makeEditorTheme({});
		EXPECT_TRUE(theme._paintStyles.empty()) << "legacy paint styles";
		EXPECT_TRUE(theme._textStyles.empty()) << "legacy text styles";
		EXPECT_TRUE(theme._imageStyles.empty()) << "legacy image styles";
	}
}
