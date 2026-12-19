#include "EditorTheme.hpp"

#include "EditorTokens.hpp"

import Editor.UI.Main;
import Engine.Core;
import Engine.Reflow;

using namespace hg::editor::ui;
using namespace hg::engine::reflow::theming;
using namespace hg::engine::reflow;
using namespace hg;

/**/

namespace {
	[[nodiscard]] ComponentStyle surface(ref<const engine::color> tint_, const f32 radius_, const Opt<engine::color> border_ = None);

	[[nodiscard]] StateLayer layer(
		const StyleStates mask_,
		const Opt<engine::color> tint_,
		const Opt<engine::color> border_ = None,
		const Opt<engine::color> ring_ = None,
		const Opt<engine::color> bar_ = None
	);

	[[nodiscard]] ComponentStyle interactive(
		ComponentStyle style_,
		ref<const engine::color> hover_,
		ref<const engine::color> press_,
		ref<const engine::color> selected_,
		const Opt<engine::color> focus_,
		const Opt<engine::color> focusBorder_,
		const Opt<engine::color> selectedBar_ = None
	);

	[[nodiscard]] ComponentStyle text(
		ref<const TypedAssetGuid<engine::assets::FontAsset>> font_,
		const f32 size_,
		const TextAlign align_,
		ref<const engine::color> color_,
		const u32 ellipsis_ = 0uL,
		const ReflowWrap wrap_ = ReflowWrap::eNone
	);
}

Theme editor::ui::makeEditorTheme(ref<const TypedAssetGuid<engine::assets::FontAsset>> font_) {

	const auto& t = editorTokens;
	const auto& n = t.coal;
	const auto clear = withAlpha(n.n0, 0.F);

	auto theme = Theme {};

	// Theme stores the caller's StringView, so every key below must be a string literal.
	theme.addComponentStyle("tab-stack"sv, surface(n.n0, t.radius.tabBand, n.n5));
	theme.addComponentStyle(
		"tab"sv,
		interactive(surface(clear, t.radius.menuItem), n.n2, n.n1, n.n4, None, t.frost.v500)
	);
	theme.addComponentStyle("edge-strip"sv, surface(n.n1, 0.F));
	theme.addComponentStyle("status-footer"sv, surface(n.n1, 0.F));

	theme.addComponentStyle("panel-placeholder"sv, surface(n.n3, t.radius.island, n.n5));
	theme.addComponentStyle("[Card] > background"sv, surface(n.n3, t.radius.island, n.n5));

	theme.addComponentStyle("[Paint]"sv, surface(n.n3, 0.F));
	theme.addComponentStyle("[AssetBrowser]"sv, surface(n.n3, 0.F));
	theme.addComponentStyle("[SceneHierarchy]"sv, surface(n.n3, 0.F));
	theme.addComponentStyle("[PropertySectionHeader]"sv, surface(n.n3, 6.F));

	theme.addComponentStyle("dialog-scrim"sv, surface(withAlpha(n.n0, 0.62F), 0.F));
	theme.addComponentStyle("dialog-card"sv, surface(n.n3, t.radius.modal, n.n6));

	theme.addComponentStyle("popover"sv, surface(n.n4, t.radius.popup, n.n6));
	theme.addComponentStyle("notification-history"sv, surface(n.n4, t.radius.popup, n.n6));
	{
		auto menu = surface(n.n4, t.radius.popup, n.n6);
		menu.box.with<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 220.F });
		theme.addComponentStyle("[Menu] > background"sv, ::hg::move(menu));
	}

	theme.addComponentStyle("tooltip"sv, surface(n.n5, t.radius.tooltip, n.n7));

	theme.addComponentStyle("toast-info"sv, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle("toast-success"sv, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle("toast-warning"sv, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle("toast-error"sv, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle("toast-info-icon"sv, surface(t.semantic.info, t.radius.checkbox));
	theme.addComponentStyle("toast-success-icon"sv, surface(t.semantic.success, t.radius.checkbox));
	theme.addComponentStyle("toast-warning-icon"sv, surface(t.semantic.warning, t.radius.checkbox));
	theme.addComponentStyle("toast-error-icon"sv, surface(t.semantic.danger, t.radius.checkbox));

	theme.addComponentStyle(
		"button"sv,
		interactive(surface(n.n5, t.radius.field, n.n6), n.n6, n.n5, t.frost.v800, None, t.frost.v500)
	);
	theme.addComponentStyle(
		"ghost-button"sv,
		interactive(surface(clear, t.radius.menuItem), n.n5, n.n4, n.n5, None, t.frost.v500)
	);
	{
		auto menuItem = interactive(surface(clear, t.radius.menuItem), n.n5, n.n4, n.n5, n.n5, None);
		menuItem.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, t.size.menuRow });
		menuItem.box.with<attr::BoxLayout::maxHeight>(ReflowUnit { ReflowUnitType::eAbsolute, t.size.menuRow });
		menuItem.box.with<attr::BoxLayout::widthGrow>(1.F);
		theme.addComponentStyle("menu-item"sv, ::hg::move(menuItem));
	}
	{
		auto treeRow = interactive(
			surface(clear, t.radius.menuItem), n.n4, n.n3, t.frost.v800, None, t.frost.v500, t.frost.v500
		);
		treeRow.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, t.size.listRow });
		treeRow.box.with<attr::BoxLayout::maxHeight>(ReflowUnit { ReflowUnitType::eAbsolute, t.size.listRow });
		treeRow.box.with<attr::BoxLayout::widthGrow>(1.F);
		theme.addComponentStyle("tree-row"sv, ::hg::move(treeRow));
	}
	theme.addComponentStyle(
		"asset-tile"sv,
		interactive(surface(n.n2, t.radius.menuItem), n.n4, n.n3, t.frost.v800, None, t.frost.v500)
	);

	{
		using enum InteractiveStateFlagBits;
		auto field = surface(n.n2, t.radius.field, n.n6);
		field.states.emplace_back(layer(StyleStates { eHover }, n.n4, n.n7));
		field.states.emplace_back(
			layer(StyleStates { eFocus }, n.n2, t.frost.v500, withAlpha(t.frost.v500, 0.18F))
		);
		field.states.emplace_back(
			layer(StyleStates { eInvalid }, None, t.semantic.danger, withAlpha(t.semantic.danger, 0.15F))
		);
		auto disabled = layer(StyleStates { eDisable }, withAlpha(n.n2, 0.45F), withAlpha(n.n6, 0.45F));
		disabled.paint.with<attr::PaintStyle::ringWidth>(0.F);
		field.states.emplace_back(::hg::move(disabled));
		theme.addComponentStyle("field"sv, ::hg::move(field));
	}
	theme.addComponentStyle("[MenuSpacer] > line"sv, surface(n.n6, 0.F));
	theme.addComponentStyle("[DropMarkers]"sv, surface(withAlpha(t.frost.v500, 0.35F), 0.F));

	/**/

	theme.addComponentStyle("[Text]"sv, text(font_, t.type.base, TextAlign::eTopLeft, n.n11));
	theme.addComponentStyle("[MenuItem] > title"sv, text(font_, t.type.base, TextAlign::eMiddleLeft, n.n11));
	theme.addComponentStyle("[MenuItem] > shortcut"sv, text(font_, t.type.small, TextAlign::eMiddleRight, n.n8));
	theme.addComponentStyle("[MenuItem] > title-danger"sv, text(font_, t.type.base, TextAlign::eMiddleLeft, t.semantic.dangerText));
	theme.addComponentStyle(
		"[AssetBrowserItem] > title"sv,
		text(font_, t.type.base, TextAlign::eTopLeft, n.n12, 1uL, ReflowWrap::eNoWrap)
	);
	theme.addComponentStyle(
		"[AssetBrowserItem] > label"sv,
		text(font_, t.type.secondary, TextAlign::eTopLeft, n.n9, 1uL, ReflowWrap::eNoWrap)
	);
	theme.addComponentStyle("viewport-stat"sv, text(font_, t.type.secondary, TextAlign::eTopLeft, n.n11));

	{
		// Identity tint (Ruling 13): the image keeps its own colours.
		auto image = ComponentStyle {};
		image.image = StyleRule<ImageStyleAttributes>::full(
			ImageStyleAttributes { ReflowAlphaMode::eNone, engine::color { 255.F, 255.F, 255.F, 255.F } }
		);
		theme.addComponentStyle("[Image]"sv, ::hg::move(image));
	}

	return theme;
}

void editor::ui::setupEditorTheme(ref<Theming> theming_) {

	const auto fontGuid = static_cast<ptr<editor::EditorUI>>(
		engine::Engine::getEngine()->getModules().getSubModule(editor::EditorUIDepKey).get()
	)->getDefaultFontGuid();

	// TODO: Cleanup!?
	auto fontTypedGuid = TypedAssetGuid<engine::assets::FontAsset> {};
	*static_cast<AssetGuid*>(static_cast<void*>(&fontTypedGuid)) = fontGuid;

	theming_.storeBaseTheme(makeEditorTheme(fontTypedGuid));
}

ref<const Theming> editor::ui::getEditorTheming() {
	const auto reflowModule = engine::Engine::getEngine()->getModules().getSubModule(engine::ReflowDepKey);
	::hg::assertrt(reflowModule != nullptr);
	return static_cast<ref<const engine::Reflow>>(*reflowModule).getTheming();
}

/**/

namespace {
	constexpr f32 focusRingWidth = 3.F;
	constexpr f32 selectionBarWidth = 2.F;

	ComponentStyle surface(ref<const engine::color> tint_, const f32 radius_, const Opt<engine::color> border_) {
		auto style = ComponentStyle {};
		style.paint.with<attr::PaintStyle::tint>(tint_);
		style.paint.with<attr::PaintStyle::borderRadius>(math::fvec4 { radius_ });
		style.paint.with<attr::PaintStyle::borderColor>(border_.value_or(withAlpha(editorTokens.coal.n0, 0.F)));
		style.paint.with<attr::PaintStyle::borderWidth>(border_.has_value() ? editorTokens.size.border : 0.F);

		return style;
	}

	StateLayer layer(
		const StyleStates mask_,
		const Opt<engine::color> tint_,
		const Opt<engine::color> border_,
		const Opt<engine::color> ring_,
		const Opt<engine::color> bar_
	) {
		auto result = StateLayer { .mask = mask_ };

		if (tint_.has_value()) {
			result.paint.with<attr::PaintStyle::tint>(tint_.value());
		}

		if (border_.has_value()) {
			result.paint.with<attr::PaintStyle::borderColor>(border_.value());
			result.paint.with<attr::PaintStyle::borderWidth>(editorTokens.size.border);
		}

		if (ring_.has_value()) {
			result.paint.with<attr::PaintStyle::ringColor>(ring_.value());
			result.paint.with<attr::PaintStyle::ringWidth>(focusRingWidth);
		}

		if (bar_.has_value()) {
			result.paint.with<attr::PaintStyle::barColor>(bar_.value());
			result.paint.with<attr::PaintStyle::barWidth>(selectionBarWidth);
		}

		return result;
	}

	ComponentStyle interactive(
		ComponentStyle style_,
		ref<const engine::color> hover_,
		ref<const engine::color> press_,
		ref<const engine::color> selected_,
		const Opt<engine::color> focus_,
		const Opt<engine::color> focusBorder_,
		const Opt<engine::color> selectedBar_
	) {
		using enum InteractiveStateFlagBits;

		// selected|hover keeps the selected fill: single-bit precedence would put hover above selected.
		// Press ranks above hover, so a hover|press layer is not needed.
		style_.states.emplace_back(layer(StyleStates { eHover }, hover_));
		style_.states.emplace_back(layer(StyleStates { ePress }, press_));
		style_.states.emplace_back(layer(StyleStates { eSelected }, selected_, None, None, selectedBar_));
		style_.states.emplace_back(layer(StyleStates { eSelected } | StyleStates { eHover }, selected_, None, None, selectedBar_));
		style_.states.emplace_back(layer(StyleStates { eFocus }, focus_, focusBorder_));

		return style_;
	}

	ComponentStyle text(
		ref<const TypedAssetGuid<engine::assets::FontAsset>> font_,
		const f32 size_,
		const TextAlign align_,
		ref<const engine::color> color_,
		const u32 ellipsis_,
		const ReflowWrap wrap_
	) {
		auto style = ComponentStyle {};
		style.text = StyleRule<TextStyleAttributes>::full(TextStyleAttributes { font_, size_, 1.F, align_, ellipsis_, wrap_, color_ });

		return style;
	}
}
