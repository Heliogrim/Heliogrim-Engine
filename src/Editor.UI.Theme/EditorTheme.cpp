#include "EditorTheme.hpp"

#include "EditorTokens.hpp"

import Editor.UI;
import Editor.UI.Main;
import Engine.Core;
import Engine.Reflow;
import Engine.Reflow.Uikit;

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

	[[nodiscard]] StateLayer textLayer(const StyleStates mask_, ref<const engine::color> color_);

	/** Pins the box to an absolute size per axis; None leaves the axis alone. */
	void fixedSize(ref<ComponentStyle> style_, const Opt<f32> width_, const Opt<f32> height_);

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

	// Theme stores the caller's StringView, so every key below must have static storage.
	{
		auto band = surface(clear, 0.F);
		fixedSize(band, None, t.size.islandHeader);
		theme.addComponentStyle(uikit::UikitComponentNames::tabStack, ::hg::move(band));
	}
	theme.addComponentStyle(uikit::UikitComponentNames::island, surface(n.n3, t.radius.island, n.n5));
	{
		auto divider = surface(n.n5, 0.F);
		fixedSize(divider, None, t.size.border);
		divider.box.with<attr::BoxLayout::widthGrow>(1.F);
		theme.addComponentStyle(uikit::UikitComponentNames::islandDivider, ::hg::move(divider));
	}
	{
		auto action = surface(clear, t.radius.field);
		fixedSize(action, t.size.iconButton, t.size.iconButton);
		action.states.emplace_back(layer(StyleStates { InteractiveStateFlagBits::eHover }, n.n5));
		action.states.emplace_back(layer(StyleStates { InteractiveStateFlagBits::ePress }, n.n4));
		theme.addComponentStyle(uikit::UikitComponentNames::islandAction, ::hg::move(action));
	}
	{
		auto handle = surface(clear, 0.F);
		fixedSize(handle, t.size.islandGap, t.size.islandGap);
		theme.addComponentStyle(uikit::UikitComponentNames::splitHandle, ::hg::move(handle));
	}
	theme.addComponentStyle(
		uikit::UikitComponentNames::tab,
		interactive(surface(clear, t.radius.menuItem), n.n2, n.n1, n.n4, None, t.frost.v500)
	);
	{
		using enum InteractiveStateFlagBits;
		auto slot = surface(clear, t.radius.tabSlot);
		fixedSize(slot, t.size.tabSlot, t.size.tabSlot);
		slot.states.emplace_back(layer(StyleStates { eHover }, n.n6));
		theme.addComponentStyle(uikit::UikitComponentNames::tabSlot, ::hg::move(slot));

		auto dirty = surface(n.n11, t.size.tabDot / 2.F);
		fixedSize(dirty, t.size.tabDot, t.size.tabDot);
		theme.addComponentStyle(uikit::UikitComponentNames::tabDirty, ::hg::move(dirty));

		auto title = text(font_, t.type.base, TextAlign::eMiddleLeft, n.n9);
		title.states.emplace_back(textLayer(StyleStates { eHover }, n.n11));
		title.states.emplace_back(textLayer(StyleStates { eSelected }, n.n12));
		title.states.emplace_back(textLayer(StyleStates { eSelected } | StyleStates { eHover }, n.n12));
		theme.addComponentStyle(uikit::UikitComponentNames::tabTitle, ::hg::move(title));

		theme.addComponentStyle(uikit::UikitComponentNames::tabClose, text(font_, t.type.small, TextAlign::eMiddleCenter, n.n9));

		// One style tints both the placeholder surface and the image (Ruling 13).
		auto icon = surface(n.n9, t.radius.tabSlot);
		fixedSize(icon, t.size.icon, t.size.icon);
		icon.image.with<attr::ImageStyle::tint>(n.n9);
		auto active = layer(StyleStates { eSelected }, t.ember.v400);
		active.image.with<attr::ImageStyle::tint>(t.ember.v400);
		icon.states.emplace_back(::hg::move(active));
		theme.addComponentStyle(EditorUiComponentNames::tabIcon, ::hg::move(icon));
	}
	theme.addComponentStyle(uikit::UikitComponentNames::edgeStrip, surface(n.n1, 0.F));
	theme.addComponentStyle(EditorUiComponentNames::shellBase, surface(n.n1, 0.F));
	{
		auto footer = surface(n.n1, 0.F);
		fixedSize(footer, None, t.size.footer);
		theme.addComponentStyle(EditorUiComponentNames::statusFooter, ::hg::move(footer));

		auto rule = surface(n.n4, 0.F);
		fixedSize(rule, None, t.size.border);
		rule.box.with<attr::BoxLayout::widthGrow>(1.F);
		theme.addComponentStyle(EditorUiComponentNames::statusFooterDivider, ::hg::move(rule));

		theme.addComponentStyle(EditorUiComponentNames::statusFooterText, text(font_, t.type.small, TextAlign::eMiddleLeft, n.n9));
	}

	{
		auto header = surface(n.n1, 0.F);
		fixedSize(header, None, t.size.header);
		theme.addComponentStyle(EditorUiComponentNames::headerBar, ::hg::move(header));

		theme.addComponentStyle(EditorUiComponentNames::headerMenuText, text(font_, t.type.base, TextAlign::eMiddleLeft, n.n10));

		auto field = surface(n.n3, t.radius.field, n.n5);
		fixedSize(field, t.size.ctrlkWidth, t.size.ctrlkHeight);
		theme.addComponentStyle(EditorUiComponentNames::ctrlkField, ::hg::move(field));

		theme.addComponentStyle(EditorUiComponentNames::ctrlkText, text(font_, t.type.secondary, TextAlign::eMiddleLeft, n.n8));
		theme.addComponentStyle(EditorUiComponentNames::kbd, surface(n.n6, t.radius.kbd));
		theme.addComponentStyle(EditorUiComponentNames::kbdText, text(font_, t.type.caps, TextAlign::eMiddleCenter, n.n11));
	}

	theme.addComponentStyle(EditorUiComponentNames::panelPlaceholder, surface(n.n3, 0.F));
	theme.addComponentStyle("[Card] > background"sv, surface(n.n3, t.radius.island, n.n5));

	theme.addComponentStyle("[Paint]"sv, surface(n.n3, 0.F));
	theme.addComponentStyle("[AssetBrowser]"sv, surface(n.n3, 0.F));
	theme.addComponentStyle("[SceneHierarchy]"sv, surface(n.n3, 0.F));
	theme.addComponentStyle("[PropertySectionHeader]"sv, surface(n.n3, 6.F));

	theme.addComponentStyle(uikit::UikitComponentNames::dialogScrim, surface(withAlpha(n.n0, 0.62F), 0.F));
	theme.addComponentStyle(uikit::UikitComponentNames::dialogCard, surface(n.n3, t.radius.modal, n.n6));

	theme.addComponentStyle(EditorUiComponentNames::popover, surface(n.n4, t.radius.popup, n.n6));
	theme.addComponentStyle(uikit::UikitComponentNames::notificationHistory, surface(n.n4, t.radius.popup, n.n6));
	{
		auto menu = surface(n.n4, t.radius.popup, n.n6);
		menu.box.with<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 220.F });
		theme.addComponentStyle("[Menu] > background"sv, ::hg::move(menu));
	}

	theme.addComponentStyle(EditorUiComponentNames::tooltip, surface(n.n5, t.radius.tooltip, n.n7));

	theme.addComponentStyle(uikit::UikitComponentNames::toastInfo, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle(uikit::UikitComponentNames::toastSuccess, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle(uikit::UikitComponentNames::toastWarning, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle(uikit::UikitComponentNames::toastError, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle(uikit::UikitComponentNames::toastInfoIcon, surface(t.semantic.info, t.radius.checkbox));
	theme.addComponentStyle(uikit::UikitComponentNames::toastSuccessIcon, surface(t.semantic.success, t.radius.checkbox));
	theme.addComponentStyle(uikit::UikitComponentNames::toastWarningIcon, surface(t.semantic.warning, t.radius.checkbox));
	theme.addComponentStyle(uikit::UikitComponentNames::toastErrorIcon, surface(t.semantic.danger, t.radius.checkbox));

	theme.addComponentStyle(
		uikit::UikitComponentNames::button,
		interactive(surface(n.n5, t.radius.field, n.n6), n.n6, n.n5, t.frost.v800, None, t.frost.v500)
	);
	theme.addComponentStyle(
		uikit::UikitComponentNames::ghostButton,
		interactive(surface(clear, t.radius.menuItem), n.n5, n.n4, n.n5, None, t.frost.v500)
	);
	{
		auto menuItem = interactive(surface(clear, t.radius.menuItem), n.n5, n.n4, n.n5, n.n5, None);
		menuItem.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, t.size.menuRow });
		menuItem.box.with<attr::BoxLayout::maxHeight>(ReflowUnit { ReflowUnitType::eAbsolute, t.size.menuRow });
		menuItem.box.with<attr::BoxLayout::widthGrow>(1.F);
		theme.addComponentStyle(EditorUiComponentNames::menuItem, ::hg::move(menuItem));
	}
	{
		auto treeRow = interactive(
			surface(clear, t.radius.menuItem), n.n4, n.n3, t.frost.v800, None, t.frost.v500, t.frost.v500
		);
		treeRow.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, t.size.listRow });
		treeRow.box.with<attr::BoxLayout::maxHeight>(ReflowUnit { ReflowUnitType::eAbsolute, t.size.listRow });
		treeRow.box.with<attr::BoxLayout::widthGrow>(1.F);
		theme.addComponentStyle(uikit::UikitComponentNames::treeRow, ::hg::move(treeRow));
	}
	theme.addComponentStyle(
		EditorUiComponentNames::assetTile,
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
		theme.addComponentStyle(uikit::UikitComponentNames::field, ::hg::move(field));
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
	theme.addComponentStyle(EditorUiComponentNames::viewportStat, text(font_, t.type.secondary, TextAlign::eTopLeft, n.n11));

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

	StateLayer textLayer(const StyleStates mask_, ref<const engine::color> color_) {
		auto result = StateLayer { .mask = mask_ };
		result.text.with<attr::TextStyle::color>(color_);

		return result;
	}

	void fixedSize(ref<ComponentStyle> style_, const Opt<f32> width_, const Opt<f32> height_) {
		if (width_.has_value()) {
			style_.box.with<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, width_.value() });
			style_.box.with<attr::BoxLayout::maxWidth>(ReflowUnit { ReflowUnitType::eAbsolute, width_.value() });
		}

		if (height_.has_value()) {
			style_.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, height_.value() });
			style_.box.with<attr::BoxLayout::maxHeight>(ReflowUnit { ReflowUnitType::eAbsolute, height_.value() });
		}
	}
}
