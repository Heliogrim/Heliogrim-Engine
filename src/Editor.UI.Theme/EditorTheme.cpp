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

	/** Adds a layer which paints an image style and its tint in one colour. */
	void addImageLayer(ref<ComponentStyle> style_, const StyleStates mask_, ref<const engine::color> tint_);

	/** Pins the box to an absolute size per axis; None leaves the axis alone. */
	void fixedSize(ref<ComponentStyle> style_, const Opt<f32> width_, const Opt<f32> height_);

	/** A clear style that only takes room: pads, gaps and slots. */
	void addSpace(
		ref<Theme> theme_,
		ref<const engine::color> clear_,
		const StringView name_,
		const Opt<f32> width_,
		const Opt<f32> height_
	);

	/** Button surface: fill and border per state; focus keeps the frost border, disabled dims everything. */
	[[nodiscard]] ComponentStyle buttonSurface(
		const f32 height_,
		ref<const engine::color> fill_,
		const Opt<engine::color> border_,
		ref<const engine::color> hover_,
		ref<const engine::color> press_
	);

	/** Button label: colour per state, box pinned to the button's height so it centres vertically. */
	[[nodiscard]] ComponentStyle buttonText(
		ref<const TypedAssetGuid<engine::assets::FontAsset>> font_,
		const f32 size_,
		const f32 height_,
		ref<const engine::color> color_,
		ref<const engine::color> hover_
	);

	[[nodiscard]] ComponentStyle text(
		ref<const TypedAssetGuid<engine::assets::FontAsset>> font_,
		const f32 size_,
		const TextAlign align_,
		ref<const engine::color> color_,
		const u32 ellipsis_ = 0uL,
		const ReflowWrap wrap_ = ReflowWrap::eNone
	);

	/** Label text: the padding sits on the text's own box, so the label surface behind it sizes itself. */
	[[nodiscard]] ComponentStyle paddedText(
		ref<const TypedAssetGuid<engine::assets::FontAsset>> font_,
		const f32 size_,
		const TextAlign align_,
		ref<const engine::color> color_,
		const Padding padding_,
		const ReflowWrap wrap_ = ReflowWrap::eNone
	);

	/** Centers the child inside an inset which holds its focus ring; never shrinks unless a caller overrides it. */
	[[nodiscard]] ComponentStyle ringHost(const f32 inset_);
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
		using enum InteractiveStateFlagBits;

		auto action = surface(clear, t.radius.field);
		fixedSize(action, t.size.iconButton, t.size.iconButton);
		action.states.emplace_back(layer(StyleStates { eHover }, n.n5));
		action.states.emplace_back(layer(StyleStates { ePress }, n.n4));
		// "On" keeps its fill under hover and press, which outrank a plain selected layer.
		action.states.emplace_back(layer(StyleStates { eSelected }, t.frost.v800));
		action.states.emplace_back(layer(StyleStates { eSelected } | StyleStates { eHover }, t.frost.v800));
		action.states.emplace_back(layer(StyleStates { eSelected } | StyleStates { ePress }, t.frost.v800));
		action.states.emplace_back(layer(StyleStates { eFocus }, None, t.frost.v500));
		action.states.emplace_back(layer(StyleStates { eDisable }, dimmed(clear)));
		action.states.emplace_back(layer(StyleStates { eDisable } | StyleStates { eSelected }, dimmed(t.frost.v800)));
		theme.addComponentStyle(uikit::UikitComponentNames::islandAction, ::hg::move(action));

		auto glyph = surface(n.n9, 0.F);
		fixedSize(glyph, t.size.iconButtonGlyph, t.size.iconButtonGlyph);
		glyph.image.with<attr::ImageStyle::tint>(n.n9);
		addImageLayer(glyph, StyleStates { eHover }, n.n11);
		addImageLayer(glyph, StyleStates { eSelected }, t.frost.v500);
		addImageLayer(glyph, StyleStates { eSelected } | StyleStates { eHover }, t.frost.v500);
		addImageLayer(glyph, StyleStates { eSelected } | StyleStates { ePress }, t.frost.v500);
		addImageLayer(glyph, StyleStates { eDisable }, dimmed(n.n9));
		addImageLayer(glyph, StyleStates { eDisable } | StyleStates { eSelected }, dimmed(t.frost.v500));
		theme.addComponentStyle(EditorUiComponentNames::iconButtonGlyph, ::hg::move(glyph));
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

		addSpace(theme, clear, uikit::UikitComponentNames::tabBandPadStart, t.size.tabBandPadStart, None);
		addSpace(theme, clear, uikit::UikitComponentNames::tabBandPadEnd, t.size.tabBandPadEnd, None);
		addSpace(theme, clear, uikit::UikitComponentNames::tabGap, t.size.tabGap, None);
		addSpace(theme, clear, uikit::UikitComponentNames::tabPadX, t.size.tabPadX, None);
		addSpace(theme, clear, uikit::UikitComponentNames::tabPadY, None, t.size.tabPadY);
		addSpace(theme, clear, uikit::UikitComponentNames::tabContentGap, t.size.tabContentGap, None);

		auto dirty = surface(n.n11, t.size.tabDot / 2.F);
		fixedSize(dirty, t.size.tabDot, t.size.tabDot);
		theme.addComponentStyle(uikit::UikitComponentNames::tabDirty, ::hg::move(dirty));

		auto title = text(font_, t.type.base, TextAlign::eMiddleLeft, n.n9);
		title.states.emplace_back(textLayer(StyleStates { eHover }, n.n11));
		title.states.emplace_back(textLayer(StyleStates { eSelected }, n.n12));
		title.states.emplace_back(textLayer(StyleStates { eSelected } | StyleStates { eHover }, n.n12));
		theme.addComponentStyle(uikit::UikitComponentNames::tabTitle, ::hg::move(title));

		theme.addComponentStyle(
			uikit::UikitComponentNames::tabClose,
			// no padding, or the glyph widens its slot on hover and pushes the next tab
			paddedText(font_, t.type.small, TextAlign::eMiddleCenter, n.n9, Padding {})
		);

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

		theme.addComponentStyle(EditorUiComponentNames::kitGalleryCaption, text(font_, t.type.base, TextAlign::eMiddleLeft, n.n8));
		theme.addComponentStyle(EditorUiComponentNames::ctrlkText, text(font_, t.type.secondary, TextAlign::eMiddleLeft, n.n8));
	}

	{
		using enum InteractiveStateFlagBits;

		const auto windowButton = [&](ref<const engine::color> hover_, ref<const engine::color> press_) {
			auto style = surface(clear, 0.F);
			fixedSize(style, t.size.windowButton, t.size.header);
			style.states.emplace_back(layer(StyleStates { eHover }, hover_));
			style.states.emplace_back(layer(StyleStates { ePress }, press_));

			return style;
		};
		theme.addComponentStyle(EditorUiComponentNames::windowButton, windowButton(n.n6, n.n5));
		theme.addComponentStyle(EditorUiComponentNames::windowCloseButton, windowButton(t.windowClose.hover, t.windowClose.press));

		auto glyph = surface(n.n10, 0.F);
		fixedSize(glyph, t.size.windowGlyph, t.size.windowGlyph);
		theme.addComponentStyle(EditorUiComponentNames::windowGlyph, ::hg::move(glyph));
	}

	{
		using Names = uikit::UikitComponentNames;
		using enum InteractiveStateFlagBits;
		const auto& b = t.badge;
		const auto& sz = t.size;

		theme.addComponentStyle(Names::kbd, surface(n.n6, t.radius.kbd));
		theme.addComponentStyle(
			Names::kbdText,
			paddedText(font_, t.type.caps, TextAlign::eMiddleCenter, n.n11, Padding { sz.kbdPadX, sz.kbdPadY, sz.kbdPadX, sz.kbdPadY })
		);

		auto chip = surface(n.n4, t.radius.chip, n.n5);
		fixedSize(chip, None, sz.chipHeight);
		chip.states.emplace_back(layer(StyleStates { eSelected }, n.n6, n.n7));

		// The chip which can be clicked starts from the display chip, which takes no hover, focus or disabled look.
		const auto onHover = StyleStates { eSelected } | StyleStates { eHover };
		const auto onDisable = StyleStates { eSelected } | StyleStates { eDisable };
		const auto onPress = StyleStates { eSelected } | StyleStates { ePress };

		auto clickChip = chip;
		clickChip.states.emplace_back(layer(StyleStates { eHover }, n.n5));
		clickChip.states.emplace_back(layer(onHover, n.n6, n.n7));
		clickChip.states.emplace_back(layer(StyleStates { ePress }, n.n4));
		clickChip.states.emplace_back(layer(onPress, n.n6, n.n7));
		clickChip.states.emplace_back(layer(StyleStates { eFocus }, None, t.frost.v500));
		clickChip.states.emplace_back(layer(StyleStates { eDisable }, dimmed(n.n4), dimmed(n.n5)));
		clickChip.states.emplace_back(layer(onDisable, dimmed(n.n6), dimmed(n.n7)));
		/* The "+N" chip of an overflow row has a stronger border and ink. */
		auto clickChipMore = surface(n.n4, t.radius.chip, n.n7);
		fixedSize(clickChipMore, None, sz.chipHeight);
		clickChipMore.states = clickChip.states;
		theme.addComponentStyle(EditorUiComponentNames::clickChipMore, ::hg::move(clickChipMore));
		theme.addComponentStyle(Names::chip, ::hg::move(chip));
		theme.addComponentStyle(EditorUiComponentNames::clickChip, ::hg::move(clickChip));

		const auto chipInk = n.n10;
		const auto chipInkOn = n.n12;

		auto chipText = paddedText(
			font_,
			t.type.chip,
			TextAlign::eMiddleCenter,
			chipInk,
			Padding { sz.chipPadX, 0.F, sz.chipPadX, 0.F }
		);
		fixedSize(chipText, None, sz.chipHeight);
		chipText.states.emplace_back(textLayer(StyleStates { eSelected }, chipInkOn));
		theme.addComponentStyle(Names::chipText, ::hg::move(chipText));

		auto clickText = text(
			font_,
			t.type.chip,
			TextAlign::eMiddleLeft,
			chipInk,
			attr::TextEllipse::end,
			ReflowWrap::eNoWrap
		);
		// The spacers are all of the padding; a text box brings 4 px of its own.
		clickText.box.with<attr::BoxLayout::padding>(Padding { 0.F, 0.F, 0.F, 0.F });
		fixedSize(clickText, None, sz.chipHeight);
		clickText.states.emplace_back(textLayer(StyleStates { eSelected }, chipInkOn));
		clickText.states.emplace_back(textLayer(StyleStates { eDisable }, dimmed(chipInk)));
		clickText.states.emplace_back(textLayer(onDisable, dimmed(chipInkOn)));
		auto clickMoreText = clickText;
		clickMoreText.text.with<attr::TextStyle::textAlign>(TextAlign::eMiddleCenter);
		clickMoreText.text.with<attr::TextStyle::color>(chipInkOn);
		theme.addComponentStyle(EditorUiComponentNames::clickChipText, ::hg::move(clickText));
		theme.addComponentStyle(EditorUiComponentNames::clickChipMoreText, ::hg::move(clickMoreText));

		auto clickIcon = surface(chipInk, 0.F);
		fixedSize(clickIcon, sz.iconButtonGlyph, sz.iconButtonGlyph);
		clickIcon.image.with<attr::ImageStyle::tint>(chipInk);
		addImageLayer(clickIcon, StyleStates { eSelected }, chipInkOn);
		addImageLayer(clickIcon, StyleStates { eDisable }, dimmed(chipInk));
		addImageLayer(clickIcon, onDisable, dimmed(chipInkOn));
		theme.addComponentStyle(EditorUiComponentNames::clickChipIcon, ::hg::move(clickIcon));

		addSpace(theme, clear, EditorUiComponentNames::clickChipPad, sz.chipPadX, None);
		addSpace(theme, clear, EditorUiComponentNames::clickChipGap, sz.chipGap, None);
		addSpace(theme, clear, EditorUiComponentNames::clickChipMoreWidth, sz.chipMoreWidth, None);

		const auto badgePad = Padding { sz.badgePadX, sz.badgePadY, sz.badgePadX, sz.badgePadY };
		for (const auto& [keys, fill, color] : std::array<std::tuple<uikit::LabelKeys, engine::color, engine::color>, 5> {
				std::tuple { uikit::badgeKeys(uikit::Tone::eNeutral), n.n5, n.n10 },
				std::tuple { uikit::badgeKeys(uikit::Tone::eBad), b.badFill, b.badText },
				std::tuple { uikit::badgeKeys(uikit::Tone::eWarn), b.warnFill, b.warnText },
				std::tuple { uikit::badgeKeys(uikit::Tone::eOk), b.okFill, b.okText },
				std::tuple { uikit::badgeKeys(uikit::Tone::eInfo), b.infoFill, t.frost.v300 }
		}) {
			theme.addComponentStyle(keys.surface, surface(fill, t.radius.badge));
			theme.addComponentStyle(keys.text, paddedText(font_, t.type.badge, TextAlign::eMiddleCenter, color, badgePad));
		}

		for (const auto& [key, color] : std::array<std::pair<StringView, engine::color>, 5> {
				std::pair { uikit::dotKey(uikit::Tone::eNeutral), n.n8 },
				std::pair { uikit::dotKey(uikit::Tone::eOk), t.semantic.success },
				std::pair { uikit::dotKey(uikit::Tone::eWarn), t.semantic.warning },
				std::pair { uikit::dotKey(uikit::Tone::eBad), t.semantic.danger },
				std::pair { uikit::dotKey(uikit::Tone::eInfo), t.frost.v500 }
		}) {
			auto dot = surface(color, sz.dot / 2.F);
			fixedSize(dot, sz.dot, sz.dot);
			dot.box.with<attr::BoxLayout::widthShrink>(0.F);
			dot.box.with<attr::BoxLayout::heightShrink>(0.F);
			theme.addComponentStyle(key, ::hg::move(dot));
		}

		auto iconGap = surface(clear, 0.F);
		fixedSize(iconGap, sz.noticeIconGap, None);
		theme.addComponentStyle(Names::noticeIconGap, ::hg::move(iconGap));

		auto padX = surface(clear, 0.F);
		fixedSize(padX, sz.noticePadX, None);
		theme.addComponentStyle(Names::noticePadX, ::hg::move(padX));

		auto padY = surface(clear, 0.F);
		fixedSize(padY, None, sz.noticePadY);
		theme.addComponentStyle(Names::noticePadY, ::hg::move(padY));

		using NoticeRow = std::tuple<uikit::LabelKeys, engine::color, engine::color, engine::color>;
		for (const auto& [keys, fill, border, color] : std::array<NoticeRow, 4> {
				std::tuple {
					uikit::noticeKeys(uikit::Tone::eWarn),
					withAlpha(t.semantic.warning, t.tint.noticeWarnFill),
					withAlpha(t.semantic.warning, t.tint.noticeWarnBorder),
					b.warnText
				},
				std::tuple {
					uikit::noticeKeys(uikit::Tone::eBad),
					withAlpha(t.semantic.danger, t.tint.noticeBadFill),
					withAlpha(t.semantic.danger, t.tint.noticeBadBorder),
					b.badText
				},
				std::tuple {
					uikit::noticeKeys(uikit::Tone::eInfo),
					withAlpha(t.frost.v500, t.tint.noticeInfoFill),
					withAlpha(t.frost.v500, t.tint.noticeInfoBorder),
					t.frost.v300
				},
				std::tuple { uikit::noticeKeys(uikit::Tone::eGrey), n.n4, n.n6, n.n10 }
			}) {
			theme.addComponentStyle(keys.surface, surface(fill, t.radius.notice, border));
			theme.addComponentStyle(
				keys.text, text(font_, t.type.secondary, TextAlign::eTopLeft, color, 0uL, ReflowWrap::eWrap)
			);
		}
	}

	{
		using Names = uikit::UikitComponentNames;
		using enum InteractiveStateFlagBits;
		const auto& sz = t.size;
		const auto clear = withAlpha(n.n0, 0.F);
		// The track border and the padding both sit between the track edge and the items.
		const auto inset = sz.segmentPad + sz.border;

		auto segment = surface(n.n2, t.radius.segment, n.n6);
		fixedSize(segment, None, sz.control);
		segment.states.emplace_back(
			layer(StyleStates { eFocus }, None, t.frost.v500, withAlpha(t.frost.v500, t.tint.segmentRing))
		);
		segment.states.emplace_back(layer(StyleStates { eDisable }, dimmed(n.n2), dimmed(n.n6)));
		theme.addComponentStyle(Names::segment, ::hg::move(segment));

		// The items span the whole track for the mixed line; surface and text keep the inset.
		const auto itemHeight = sz.control - 2.F * inset;

		auto item = surface(clear, t.radius.segmentItem);
		fixedSize(item, None, itemHeight);
		item.states.emplace_back(layer(StyleStates { eHover }, n.n4));
		item.states.emplace_back(layer(StyleStates { eSelected }, n.n6, n.n7));
		item.states.emplace_back(layer(StyleStates { eSelected } | StyleStates { eHover }, n.n6, n.n7));
		item.states.emplace_back(layer(StyleStates { eDisable } | StyleStates { eSelected }, dimmed(n.n6), dimmed(n.n7)));
		theme.addComponentStyle(Names::segmentItem, ::hg::move(item));

		auto segmentText = text(font_, t.type.base, TextAlign::eMiddleCenter, n.n10, 1uL, ReflowWrap::eNoWrap);
		segmentText.text.with<attr::TextStyle::highlightColor>(withAlpha(t.frost.v500, 0.22F));
		fixedSize(segmentText, None, itemHeight);
		segmentText.states.emplace_back(textLayer(StyleStates { eHover }, n.n11));
		segmentText.states.emplace_back(textLayer(StyleStates { eSelected }, n.n12));
		segmentText.states.emplace_back(textLayer(StyleStates { eSelected } | StyleStates { eHover }, n.n12));
		segmentText.states.emplace_back(textLayer(StyleStates { eDisable }, dimmed(n.n10)));
		segmentText.states.emplace_back(textLayer(StyleStates { eDisable } | StyleStates { eSelected }, dimmed(n.n12)));
		// never narrower than the mixed line under it, so showing the line moves nothing
		segmentText.box.with<attr::BoxLayout::minWidth>(
			ReflowUnit { ReflowUnitType::eAbsolute, t.size.mixedGlyphWidth }
		);
		theme.addComponentStyle(Names::segmentText, ::hg::move(segmentText));

		addSpace(theme, clear, Names::segmentPad, inset, None);

		addSpace(theme, clear, Names::segmentGap, sz.segmentGap, None);
	}

	{
		using Names = uikit::UikitComponentNames;
		using enum InteractiveStateFlagBits;
		const auto& sz = t.size;

		// shortcut: the focus ring has no offset slot, so it hugs the border; upgrade when the paint style gains a ring offset.
		const auto box = [&](const bool tick_) {
			auto style = surface(n.n2, t.radius.checkbox, n.n7);
			fixedSize(style, sz.checkbox, sz.checkbox);
			style.states.emplace_back(layer(StyleStates { eHover }, None, n.n9));
			style.states.emplace_back(layer(StyleStates { ePress }, None, n.n8));
			style.states.emplace_back(
				tick_ ? layer(StyleStates { eSelected }, n.n6, n.n8) : layer(StyleStates { eSelected }, None, t.frost.v600)
			);
			style.states.emplace_back(
				tick_
					? layer(StyleStates { eSelected } | StyleStates { eHover }, n.n7, n.n8)
					: layer(StyleStates { eSelected } | StyleStates { eHover }, None, t.frost.v500)
			);
			style.states.emplace_back(
				tick_
					? layer(StyleStates { eSelected } | StyleStates { ePress }, n.n6, n.n7)
					: layer(StyleStates { eSelected } | StyleStates { ePress }, None, t.frost.v600)
			);
			auto focus = layer(StyleStates { eFocus }, None, None, t.frost.v500);
			focus.paint.with<attr::PaintStyle::ringWidth>(sz.checkboxRing);
			style.states.emplace_back(::hg::move(focus));
			style.states.emplace_back(layer(StyleStates { eDisable }, dimmed(n.n2), dimmed(n.n7)));
			style.states.emplace_back(
				layer(
					StyleStates { eDisable } | StyleStates { eSelected },
					dimmed(tick_ ? n.n6 : n.n2),
					dimmed(tick_ ? n.n8 : t.frost.v600)
				)
			);
			return style;
		};
		theme.addComponentStyle(Names::checkboxBox, ringHost(sz.checkboxRingSpace));
		theme.addComponentStyle(Names::toggleHost, ringHost(sz.toggleHalo));

		theme.addComponentStyle(Names::checkboxLamp, box(false));
		theme.addComponentStyle(Names::checkboxTick, box(true));

		const auto glyph = [&](const engine::color fill_, const f32 width_, const f32 height_, const f32 radius_) {
			auto style = surface(fill_, radius_);
			fixedSize(style, width_, height_);
			style.states.emplace_back(layer(StyleStates { eDisable }, dimmed(fill_)));
			return style;
		};
		theme.addComponentStyle(Names::checkboxGlyphOff, glyph(clear, 0.F, 0.F, 0.F));
		theme.addComponentStyle(Names::checkboxLampOn, glyph(t.frost.v500, sz.lampGlyph, sz.lampGlyph, t.radius.lampGlyph));
		theme.addComponentStyle(Names::checkboxMixed, glyph(t.frost.v500, sz.mixedGlyphWidth, sz.mixedGlyphHeight, t.radius.mixedGlyph));
		// Placeholder fill until the tick glyph asset lands.
		theme.addComponentStyle(Names::checkboxTickOn, glyph(t.frost.v200, sz.tickGlyph, sz.tickGlyph, t.radius.tickGlyph));

		auto label = text(font_, t.type.secondary, TextAlign::eMiddleLeft, n.n11, 1uL, ReflowWrap::eNoWrap);
		label.states.emplace_back(textLayer(StyleStates { eDisable }, dimmed(n.n11)));
		theme.addComponentStyle(Names::checkboxText, ::hg::move(label));

		addSpace(theme, clear, Names::checkboxGap, sz.checkboxGap, None);

		auto track = surface(n.n6, t.radius.toggleTrack);
		fixedSize(track, sz.toggleWidth, sz.toggleHeight);
		track.states.emplace_back(layer(StyleStates { eSelected }, t.frost.v700));
		auto halo = layer(StyleStates { eFocus }, None, None, withAlpha(t.frost.v500, t.tint.toggleRing));
		halo.paint.with<attr::PaintStyle::ringWidth>(sz.toggleHalo);
		track.states.emplace_back(::hg::move(halo));
		track.states.emplace_back(layer(StyleStates { eDisable }, dimmed(n.n6)));
		track.states.emplace_back(layer(StyleStates { eDisable } | StyleStates { eSelected }, dimmed(t.frost.v700)));
		theme.addComponentStyle(Names::toggleTrack, ::hg::move(track));

		auto knob = surface(n.n10, t.radius.toggleKnob);
		fixedSize(knob, sz.toggleKnob, sz.toggleKnob);
		knob.states.emplace_back(layer(StyleStates { eSelected }, t.frost.v500));
		knob.states.emplace_back(layer(StyleStates { eDisable }, dimmed(n.n10)));
		knob.states.emplace_back(layer(StyleStates { eDisable } | StyleStates { eSelected }, dimmed(t.frost.v500)));
		theme.addComponentStyle(Names::toggleKnob, ::hg::move(knob));

		addSpace(theme, clear, Names::togglePad, sz.togglePad, None);

		// The ring of a handle is paint outside its box, the side padding keeps it inside the track
		auto sliderTrack = ComponentStyle {};
		fixedSize(sliderTrack, None, sz.control);
		sliderTrack.box.with<attr::BoxLayout::widthGrow>(1.F);
		sliderTrack.box.with<attr::BoxLayout::padding>(Padding { sz.sliderHandleRing, 0.F, sz.sliderHandleRing, 0.F });
		theme.addComponentStyle(Names::sliderTrack, ::hg::move(sliderTrack));

		// The bar of a slider and the segments of the cascade split
		const auto addBar = [&](
			const StringView name_,
			const engine::color color_,
			const f32 radius_,
			const f32 height_
		) {
			auto bar = surface(color_, radius_);
			fixedSize(bar, None, height_);
			bar.states.emplace_back(layer(StyleStates { eDisable }, dimmed(color_)));
			theme.addComponentStyle(name_, ::hg::move(bar));
		};
		// The ring space of the number's field comes on top of its width and out of the gap
		addSpace(theme, clear, Names::sliderGap, sz.sliderGap - sz.fieldRingSpace, None);
		addSpace(theme, clear, Names::sliderNumber, sz.sliderNumberWidth + 2.F * sz.fieldRingSpace, None);
		addSpace(theme, clear, Names::rangeNumber, sz.rangeNumberWidth + 2.F * sz.fieldRingSpace, None);
		addBar(Names::sliderBar, n.n6, t.radius.sliderBar, sz.sliderBar);
		addBar(Names::sliderFill, t.frost.v700, t.radius.sliderBar, sz.sliderBar);

		struct SliderHandle {
			StringView name {};
			ComponentStyle style {};
			f32 width = 0.F;
			f32 height = 0.F;
			engine::color ring {};
			f32 ringWidth = 0.F;
			engine::color disabledFill {};
			Opt<engine::color> disabledBorder = None;
			// Of the disabled border only
			f32 borderWidth = 0.F;
		};

		const auto addSliderHandle = [&](SliderHandle handle_) {
			auto style = ::hg::move(handle_.style);
			fixedSize(style, handle_.width, handle_.height);
			style.paint.with<attr::PaintStyle::ringColor>(handle_.ring);
			style.paint.with<attr::PaintStyle::ringWidth>(handle_.ringWidth);
			auto focus = layer(StyleStates { eFocus }, None, None, t.frost.v500);
			focus.paint.with<attr::PaintStyle::ringWidth>(sz.sliderHandleRing);
			style.states.emplace_back(::hg::move(focus));
			// Disable outranks focus, so a locked handle keeps its idle ring
			auto locked = layer(StyleStates { eDisable }, handle_.disabledFill, handle_.disabledBorder, handle_.ring);
			locked.paint.with<attr::PaintStyle::ringWidth>(handle_.ringWidth);
			if (handle_.disabledBorder.has_value()) {
				locked.paint.with<attr::PaintStyle::borderWidth>(handle_.borderWidth);
			}
			style.states.emplace_back(::hg::move(locked));
			theme.addComponentStyle(handle_.name, ::hg::move(style));
		};

		auto handle = surface(n.n12, t.radius.sliderHandle);
		handle.states.emplace_back(layer(StyleStates { eHover }, n.n11));
		// Fill and border opaque, or the bar shows through a locked handle
		addSliderHandle({
			.name = Names::sliderHandle,
			.style = ::hg::move(handle),
			.width = sz.sliderHandle,
			.height = sz.sliderHandle,
			.ring = n.n3,
			.ringWidth = sz.sliderHandleRing,
			.disabledFill = blended(dimmed(n.n12), n.n3)
		});
		addSliderHandle({
			.name = Names::sliderHandleMixed,
			.style = surface(n.n3, t.radius.sliderHandle, n.n12),
			.width = sz.sliderHandle,
			.height = sz.sliderHandle,
			.ring = n.n3,
			.ringWidth = sz.sliderHandleRing,
			.disabledFill = n.n3,
			.disabledBorder = blended(dimmed(n.n12), n.n3),
			.borderWidth = sz.border
		});

		/* Colour picker: gradient area, colour bars and swatches */

		auto colorArea = ComponentStyle {};
		fixedSize(colorArea, None, sz.colorAreaHeight);
		colorArea.box.with<attr::BoxLayout::widthGrow>(1.F);
		theme.addComponentStyle(Names::colorArea, ::hg::move(colorArea));
		// A gradient draws its own colours, of the tint only the alpha scales them
		const auto opaque = engine::color { 255.F, 255.F, 255.F, 255.F };
		for (const auto name : { Names::colorAreaHue, Names::colorAreaShade }) {
			auto gradient = surface(opaque, t.radius.colorArea);
			gradient.states.emplace_back(layer(StyleStates { eDisable }, dimmed(opaque)));
			theme.addComponentStyle(name, ::hg::move(gradient));
		}

		auto areaHandle = surface(clear, t.radius.colorAreaHandle, n.n12);
		areaHandle.paint.with<attr::PaintStyle::borderWidth>(sz.colorAreaHandleBorder);
		auto areaHover = layer(StyleStates { eHover }, None, n.n11);
		// A border colour brings the thin default width with it
		areaHover.paint.with<attr::PaintStyle::borderWidth>(sz.colorAreaHandleBorder);
		areaHover.paint.with<attr::PaintStyle::ringWidth>(sz.colorHandleDarkRingHover);
		areaHandle.states.emplace_back(::hg::move(areaHover));
		addSliderHandle({
			.name = Names::colorAreaHandle,
			.style = ::hg::move(areaHandle),
			.width = sz.colorAreaHandle,
			.height = sz.colorAreaHandle,
			.ring = t.edge.handle,
			.ringWidth = sz.colorHandleDarkRing,
			.disabledFill = clear,
			.disabledBorder = blended(dimmed(n.n12), n.n3),
			.borderWidth = sz.colorAreaHandleBorder
		});

		auto barTrack = ComponentStyle {};
		fixedSize(barTrack, None, sz.colorBarHandleHeight + 2.F * sz.sliderHandleRing);
		barTrack.box.with<attr::BoxLayout::widthGrow>(1.F);
		barTrack.box.with<attr::BoxLayout::padding>(Padding { sz.sliderHandleRing, 0.F, sz.sliderHandleRing, 0.F });
		theme.addComponentStyle(Names::colorBarTrack, ::hg::move(barTrack));
		addBar(Names::colorBar, opaque, t.radius.colorBar, sz.colorBarHeight);

		auto barHandle = surface(n.n12, t.radius.colorBarHandle);
		barHandle.states.emplace_back(layer(StyleStates { eHover }, n.n11));
		addSliderHandle({
			.name = Names::colorBarHandle,
			.style = ::hg::move(barHandle),
			.width = sz.colorBarHandleWidth,
			.height = sz.colorBarHandleHeight,
			.ring = t.edge.handle,
			.ringWidth = sz.colorHandleDarkRing,
			.disabledFill = blended(dimmed(n.n12), n.n3)
		});

		const auto addSwatch = [&](
			const StringView name_,
			ComponentStyle swatch_,
			const f32 width_,
			const f32 height_
		) {
			fixedSize(swatch_, width_, height_);
			theme.addComponentStyle(name_, ::hg::move(swatch_));
		};

		for (const auto name : { Names::colorSwatch, Names::colorSwatchRecent }) {
			auto swatch = surface(clear, t.radius.colorSwatch, t.edge.swatch);
			swatch.states.emplace_back(layer(StyleStates { eHover }, None, n.n12));
			auto focus = layer(StyleStates { eFocus }, None, None, t.frost.v500);
			focus.paint.with<attr::PaintStyle::ringWidth>(sz.sliderHandleRing);
			swatch.states.emplace_back(::hg::move(focus));
			addSwatch(name, ::hg::move(swatch), sz.colorSwatchWidth, sz.colorSwatchHeight);
		}

		// A disabled button, so it shows neither hover nor focus
		theme.addComponentStyle(Names::colorSwatchEmpty, surface(n.n3, t.radius.colorSwatch, t.edge.swatch));

		const auto addHalf = [&](const StringView name_, const math::fvec4 radius_) {
			auto half = surface(clear, 0.F);
			half.paint.with<attr::PaintStyle::borderRadius>(radius_);
			addSwatch(name_, ::hg::move(half), sz.colorPairHalfWidth, sz.colorPairHeight);
		};
		addHalf(Names::colorSwatchBefore, { t.radius.colorSwatch, 0.F, 0.F, t.radius.colorSwatch });
		addHalf(Names::colorSwatchNow, { 0.F, t.radius.colorSwatch, t.radius.colorSwatch, 0.F });

		auto pair = surface(clear, t.radius.colorSwatch, t.edge.swatch);
		fixedSize(pair, 2.F * sz.colorPairHalfWidth, sz.colorPairHeight);
		theme.addComponentStyle(Names::colorSwatchPair, ::hg::move(pair));

		/* The colour picker itself. Rows and columns cut at their own box, so parts with a ring keep its room inside */

		const auto ring = sz.fieldRingSpace;
		const auto edge = sz.border + sz.colorPickerPadding;
		const auto trackHeight = sz.colorBarHandleHeight + 2.F * sz.sliderHandleRing;
		const auto barRoom = 0.5F * (trackHeight - sz.colorBarHeight);
		const auto numbersGap = sz.colorPickerGap - barRoom - ring;

		auto picker = surface(n.n4, t.radius.popup, n.n6);
		fixedSize(picker, sz.colorPickerWidth, None);
		picker.box.with<attr::BoxLayout::widthGrow>(1.F);
		picker.box.with<attr::BoxLayout::heightGrow>(1.F);
		theme.addComponentStyle(Names::colorPicker, ::hg::move(picker));

		const auto addInset = [&](const StringView name_, const Padding padding_) {
			auto inset = ComponentStyle {};
			fixedSize(inset, sz.colorPickerWidth, None);
			inset.box.with<attr::BoxLayout::padding>(padding_);
			theme.addComponentStyle(name_, ::hg::move(inset));
		};
		addInset(Names::colorPickerTabs, { edge, edge, edge, 0.F });
		addInset(Names::colorPickerInset, { edge, 0.F, edge, 0.F });
		addInset(Names::colorPickerRingInset, { edge - ring, 0.F, edge - ring, 0.F });
		// Every cell ends with the gap to the next letter, the last one takes its gap out of the right side
		addInset(Names::colorPickerNumbersInset, { edge, 0.F, edge - sz.colorPickerFieldGap, 0.F });

		// Every page is as high as the HSV one, the highest
		auto page = ComponentStyle {};
		fixedSize(
			page,
			sz.colorPickerWidth,
			sz.colorPickerGap + sz.colorAreaHeight + (sz.colorPickerGap - barRoom) + trackHeight + numbersGap +
			sz.fieldHostHeight
		);
		page.box.with<attr::BoxLayout::placement>(ReflowPlacement::eTopLeft);
		theme.addComponentStyle(Names::colorPickerPage, ::hg::move(page));

		auto kelvin = ComponentStyle {};
		fixedSize(kelvin, sz.colorPickerKelvinWidth + 2.F * ring, None);
		theme.addComponentStyle(Names::colorPickerKelvin, ::hg::move(kelvin));

		addSpace(theme, clear, Names::colorPickerGapTabs, None, sz.colorPickerGap);
		addSpace(theme, clear, Names::colorPickerGapRows, None, sz.colorPickerGap - ring);
		addSpace(theme, clear, Names::colorPickerGapBar, None, sz.colorPickerGap - barRoom);
		addSpace(theme, clear, Names::colorPickerGapCaption, None, sz.colorPickerTightGap - barRoom);
		addSpace(theme, clear, Names::colorPickerGapNumbers, None, numbersGap);
		addSpace(theme, clear, Names::colorPickerGapSliders, None, sz.colorPickerFieldGap - 2.F * ring);
		addSpace(theme, clear, Names::colorPickerGapSwatches, None, sz.colorPickerGap - 2.F * ring);
		addSpace(theme, clear, Names::colorPickerGapRecent, None, sz.colorPickerGap - ring);
		addSpace(theme, clear, Names::colorPickerGapRecents, None, sz.colorPickerTightGap);
		addSpace(theme, clear, Names::colorPickerGapBottom, None, edge);
		addSpace(theme, clear, Names::colorPickerGapRing, ring, None);
		addSpace(theme, clear, Names::colorPickerGapBesideRing, sz.colorPickerFieldGap - ring, None);
		addSpace(theme, clear, Names::colorPickerGapBetweenRings, sz.colorPickerFieldGap - 2.F * ring, None);
		addSpace(theme, clear, Names::colorPickerGapBeside, sz.colorPickerRecentGap, None);

		// Room below the line for g, p and y, and the same above so the text stays in the middle
		const auto pickerText = paddedText(
			font_,
			t.type.caps,
			TextAlign::eMiddleLeft,
			n.n8,
			Padding { 0.F, sz.fieldTextDescent, 0.F, sz.fieldTextDescent }
		);
		theme.addComponentStyle(Names::colorPickerCaption, ComponentStyle { pickerText });
		auto letter = ComponentStyle { pickerText };
		fixedSize(letter, sz.colorPickerLetterWidth, None);
		theme.addComponentStyle(Names::colorPickerLabel, ::hg::move(letter));

		auto eyedropper = surface(clear, t.radius.field);
		fixedSize(eyedropper, sz.iconButton, sz.iconButton);
		eyedropper.states.emplace_back(layer(StyleStates { eHover }, n.n5));
		eyedropper.states.emplace_back(layer(StyleStates { ePress }, n.n4));
		theme.addComponentStyle(Names::colorPickerEyedropper, ::hg::move(eyedropper));

		/* The cascade split: ranges on an axis, and a border as the line in the middle of a handle */

		auto cascadeTrack = ComponentStyle {};
		fixedSize(cascadeTrack, None, sz.cascadeTrack);
		cascadeTrack.box.with<attr::BoxLayout::widthGrow>(1.F);
		theme.addComponentStyle(Names::cascadeTrack, ::hg::move(cascadeTrack));

		auto axis = surface(n.n1, t.radius.cascadeAxis, n.n6);
		fixedSize(axis, None, sz.cascadeAxis);
		axis.states.emplace_back(layer(StyleStates { eDisable }, dimmed(n.n1), dimmed(n.n6)));
		theme.addComponentStyle(Names::cascadeAxis, ::hg::move(axis));

		const auto farFill = withAlpha(t.frost.v700, t.tint.cascadeFar);
		const auto farFillAlt = withAlpha(t.frost.v800, t.tint.cascadeFar);
		addBar(Names::cascadeSegment, t.frost.v700, 0.F, sz.cascadeSegment);
		addBar(Names::cascadeSegmentAlt, t.frost.v800, 0.F, sz.cascadeSegment);
		addBar(Names::cascadeSegmentFar, farFill, 0.F, sz.cascadeSegment);
		addBar(Names::cascadeSegmentFarAlt, farFillAlt, 0.F, sz.cascadeSegment);

		// The padding narrows what is painted to the line, the whole handle takes the mouse
		const auto addCascadeBorder = [&](
			const StringView name_,
			ComponentStyle border_,
			const f32 lineWidth_,
			const engine::color disabledFill_,
			const Opt<engine::color> disabledBorder_
		) {
			const auto side = (sz.sliderHandle - lineWidth_) * 0.5F;
			fixedSize(border_, sz.sliderHandle, sz.cascadeBorderHeight);
			border_.box.with<attr::BoxLayout::padding>(Padding { side, 0.F, side, 0.F });
			auto focus = layer(StyleStates { eFocus }, None, None, t.frost.v500);
			focus.paint.with<attr::PaintStyle::ringWidth>(sz.sliderHandleRing);
			border_.states.emplace_back(::hg::move(focus));
			// Disable outranks focus, so a locked border drops the ring
			auto locked = layer(StyleStates { eDisable }, disabledFill_, disabledBorder_);
			locked.paint.with<attr::PaintStyle::ringWidth>(0.F);
			border_.states.emplace_back(::hg::move(locked));
			theme.addComponentStyle(name_, ::hg::move(border_));
		};
		addCascadeBorder(
			Names::cascadeBorder,
			surface(n.n12, t.radius.cascadeBorder),
			sz.cascadeBorderWidth,
			blended(dimmed(n.n12), n.n3),
			None
		);
		// Wider by its own border, else the border leaves no core to show
		addCascadeBorder(
			Names::cascadeBorderMixed,
			surface(n.n3, t.radius.cascadeBorder, n.n12),
			sz.cascadeBorderWidth + 2.F * sz.border,
			n.n3,
			blended(dimmed(n.n12), n.n3)
		);

		theme.addComponentStyle(Names::cascadeLabel, text(font_, t.type.small, TextAlign::eMiddleLeft, n.n9));
		auto endWord = text(font_, t.type.secondary, TextAlign::eMiddleLeft, n.n9);
		endWord.states.emplace_back(textLayer(StyleStates { eHover }, n.n11));
		endWord.states.emplace_back(textLayer(StyleStates { eDisable }, dimmed(n.n9)));
		theme.addComponentStyle(Names::cascadeEndText, ::hg::move(endWord));
	}

	/* The globe of a direction */
	{
		using Names = uikit::UikitComponentNames;
		using enum InteractiveStateFlagBits;
		const auto& sz = t.size;

		auto globe = ComponentStyle {};
		fixedSize(globe, sz.globe, sz.globe);
		theme.addComponentStyle(Names::directionGlobe, ::hg::move(globe));

		auto face = surface(n.n2, sz.globeFace * 0.5F, n.n7);
		fixedSize(face, sz.globeFace, sz.globeFace);
		face.states.emplace_back(layer(StyleStates { eHover }, None, n.n9));
		auto focus = layer(StyleStates { eFocus }, None, None, t.frost.v500);
		focus.paint.with<attr::PaintStyle::ringWidth>(sz.sliderHandleRing);
		face.states.emplace_back(::hg::move(focus));
		auto locked = layer(StyleStates { eDisable }, None, blended(dimmed(n.n7), n.n2));
		locked.paint.with<attr::PaintStyle::ringWidth>(0.F);
		face.states.emplace_back(::hg::move(locked));
		theme.addComponentStyle(Names::directionGlobeFace, ::hg::move(face));

		// Never drawn themselves: the globe takes the colour and the width of its lines from their border
		const auto addLine = [&](const StringView name_, const engine::color color_, const f32 width_) {
			auto line = ComponentStyle {};
			line.paint.with<attr::PaintStyle::borderColor>(color_);
			line.paint.with<attr::PaintStyle::borderWidth>(width_);
			line.states.emplace_back(layer(StyleStates { eDisable }, None, blended(dimmed(color_), n.n2)));
			theme.addComponentStyle(name_, ::hg::move(line));
		};

		// Opaque, else the needle and the dot are brighter where they overlap
		const auto front = t.semantic.warning;
		const auto back = blended(dimmed(front), n.n2);
		addLine(Names::directionGlobeGrid, n.n6, sz.globeLine);
		addLine(Names::directionGlobeNeedle, front, sz.globeNeedle);
		addLine(Names::directionGlobeNeedleBack, back, sz.globeNeedle);

		const auto addDot = [&](const StringView name_, ComponentStyle dot_, StateLayer locked_) {
			fixedSize(dot_, sz.globeDot, sz.globeDot);
			dot_.states.emplace_back(::hg::move(locked_));
			theme.addComponentStyle(name_, ::hg::move(dot_));
		};
		const auto addFilledDot = [&](const StringView name_, const engine::color color_) {
			addDot(
				name_,
				surface(color_, sz.globeDot * 0.5F),
				layer(StyleStates { eDisable }, blended(dimmed(color_), n.n2))
			);
		};
		addFilledDot(Names::directionGlobeDot, front);
		addFilledDot(Names::directionGlobeDotBack, back);
		addDot(
			Names::directionGlobeDotMixed,
			surface(clear, sz.globeDot * 0.5F, n.n12),
			layer(StyleStates { eDisable }, None, blended(dimmed(n.n12), n.n2))
		);

		theme.addComponentStyle(
			Names::directionGlobeLabel,
			text(font_, sz.globeLabelText, TextAlign::eMiddleCenter, n.n8)
		);
		// The ring space of the numbers comes out of the gap
		addSpace(theme, clear, Names::directionGap, sz.globeGap - sz.fieldRingSpace, None);
		auto numberLabel = text(font_, t.type.small, TextAlign::eMiddleLeft, n.n9);
		numberLabel.states.emplace_back(textLayer(StyleStates { InteractiveStateFlagBits::eDisable }, dimmed(n.n9)));
		theme.addComponentStyle(Names::directionNumberLabel, ::hg::move(numberLabel));
	}

	theme.addComponentStyle(EditorUiComponentNames::panelPlaceholder, surface(n.n3, 0.F));
	theme.addComponentStyle("[Card] > background"sv, surface(n.n3, t.radius.island, n.n5));

	theme.addComponentStyle("[Paint]"sv, surface(n.n3, 0.F));
	theme.addComponentStyle("[AssetBrowser]"sv, surface(n.n3, 0.F));
	theme.addComponentStyle("[SceneHierarchy]"sv, surface(n.n3, 0.F));

	theme.addComponentStyle(uikit::UikitComponentNames::dialogScrim, surface(withAlpha(n.n0, 0.62F), 0.F));
	theme.addComponentStyle(uikit::UikitComponentNames::dialogCard, surface(n.n3, t.radius.modal, n.n6));

	theme.addComponentStyle(EditorUiComponentNames::popover, surface(n.n4, t.radius.popup, n.n6));
	theme.addComponentStyle(uikit::UikitComponentNames::notificationHistory, surface(n.n4, t.radius.popup, n.n6));
	{
		auto menu = surface(n.n4, t.radius.popup, n.n6);
		menu.box.with<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 220.F });
		theme.addComponentStyle("[Menu] > background"sv, ::hg::move(menu));
	}

	{
		using Names = uikit::UikitComponentNames;
		const auto& sz = t.size;

		theme.addComponentStyle(Names::tooltip, surface(n.n4, t.radius.tooltip, n.n6));
		theme.addComponentStyle(
			Names::tooltipText, text(font_, t.type.small, TextAlign::eMiddleLeft, n.n12, 1uL, ReflowWrap::eNoWrap)
		);

		auto padX = surface(clear, 0.F);
		fixedSize(padX, sz.tooltipPadX, None);
		theme.addComponentStyle(Names::tooltipPadX, ::hg::move(padX));

		auto padY = surface(clear, 0.F);
		fixedSize(padY, None, sz.tooltipPadY);
		theme.addComponentStyle(Names::tooltipPadY, ::hg::move(padY));

		auto kbdGap = surface(clear, 0.F);
		fixedSize(kbdGap, sz.tooltipKbdGap, None);
		theme.addComponentStyle(Names::tooltipKbdGap, ::hg::move(kbdGap));
	}

	theme.addComponentStyle(uikit::UikitComponentNames::toastInfo, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle(uikit::UikitComponentNames::toastSuccess, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle(uikit::UikitComponentNames::toastWarning, surface(n.n2, 10.F, n.n7));
	theme.addComponentStyle(uikit::UikitComponentNames::toastError, surface(n.n2, 10.F, n.n7));
	// The icon placeholders size themselves; the toast card pins the same size on its own icon.
	for (const auto& [key, color] : std::array<std::pair<StringView, engine::color>, 4> {
			std::pair { uikit::UikitComponentNames::toastInfoIcon, t.semantic.info },
			std::pair { uikit::UikitComponentNames::toastSuccessIcon, t.semantic.success },
			std::pair { uikit::UikitComponentNames::toastWarningIcon, t.semantic.warning },
			std::pair { uikit::UikitComponentNames::toastErrorIcon, t.semantic.danger }
	}) {
		auto icon = surface(color, t.radius.checkbox);
		fixedSize(icon, t.size.toastIcon, t.size.toastIcon);
		theme.addComponentStyle(key, ::hg::move(icon));
	}

	{
		using Names = uikit::UikitComponentNames;
		const auto ember = t.ember;
		const auto danger = t.semantic.danger;

		// Spacers inside the button row: the kit has no padding or gap of its own, the theme sizes them here.
		for (const auto& [key, width] : std::array<std::pair<StringView, f32>, 3> {
			std::pair { Names::buttonPad, t.size.buttonPad },
			std::pair { Names::buttonPadSmall, t.size.buttonPadSmall },
			std::pair { Names::buttonIconGap, t.size.buttonIconGap }
		}) {
			auto spacer = surface(clear, 0.F);
			fixedSize(spacer, width, None);
			theme.addComponentStyle(key, ::hg::move(spacer));
		}

		// Secondary
		theme.addComponentStyle(Names::button, buttonSurface(t.size.control, n.n5, n.n6, n.n6, n.n5));
		theme.addComponentStyle(Names::buttonSmall, buttonSurface(t.size.controlSmall, n.n5, n.n6, n.n6, n.n5));
		theme.addComponentStyle(Names::buttonText, buttonText(font_, t.type.base, t.size.control, n.n11, n.n12));
		theme.addComponentStyle(
			Names::buttonTextSmall,
			buttonText(font_, t.type.secondary, t.size.controlSmall, n.n11, n.n12)
		);

		// Primary
		const auto primaryFill = withAlpha(ember.v500, t.tint.primaryFill);
		const auto primaryBorder = withAlpha(ember.v500, t.tint.primaryBorder);
		const auto primaryHover = withAlpha(ember.v500, t.tint.primaryHover);
		const auto primaryPress = withAlpha(ember.v600, t.tint.primaryPress);
		theme.addComponentStyle(
			Names::primaryButton,
			buttonSurface(t.size.control, primaryFill, primaryBorder, primaryHover, primaryPress)
		);
		theme.addComponentStyle(
			Names::primaryButtonSmall,
			buttonSurface(t.size.controlSmall, primaryFill, primaryBorder, primaryHover, primaryPress)
		);
		theme.addComponentStyle(
			Names::primaryButtonText,
			buttonText(font_, t.type.base, t.size.control, ember.v300, ember.v300)
		);
		theme.addComponentStyle(
			Names::primaryButtonTextSmall,
			buttonText(font_, t.type.secondary, t.size.controlSmall, ember.v300, ember.v300)
		);

		// Destructive
		const auto dangerFill = withAlpha(danger, t.tint.dangerFill);
		const auto dangerBorder = withAlpha(danger, t.tint.dangerBorder);
		const auto dangerHover = withAlpha(danger, t.tint.dangerHover);
		const auto dangerPress = withAlpha(danger, t.tint.dangerPress);
		theme.addComponentStyle(
			Names::destructiveButton,
			buttonSurface(t.size.control, dangerFill, dangerBorder, dangerHover, dangerPress)
		);
		theme.addComponentStyle(
			Names::destructiveButtonSmall,
			buttonSurface(t.size.controlSmall, dangerFill, dangerBorder, dangerHover, dangerPress)
		);
		theme.addComponentStyle(
			Names::destructiveButtonText,
			buttonText(font_, t.type.base, t.size.control, t.semantic.dangerText, t.semantic.dangerText)
		);
		theme.addComponentStyle(
			Names::destructiveButtonTextSmall,
			buttonText(font_, t.type.secondary, t.size.controlSmall, t.semantic.dangerText, t.semantic.dangerText)
		);

		// Ghost
		theme.addComponentStyle(Names::ghostButton, buttonSurface(t.size.control, clear, None, n.n6, n.n5));
		theme.addComponentStyle(Names::ghostButtonSmall, buttonSurface(t.size.controlSmall, clear, None, n.n6, n.n5));
		theme.addComponentStyle(
			Names::ghostButtonText,
			buttonText(font_, t.type.base, t.size.control, n.n10, n.n12)
		);
		theme.addComponentStyle(
			Names::ghostButtonTextSmall,
			buttonText(font_, t.type.secondary, t.size.controlSmall, n.n10, n.n12)
		);
	}
	{
		auto menuItem = interactive(surface(clear, t.radius.menuItem), n.n5, n.n4, n.n5, None, None);
		menuItem.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, t.size.menuRow });
		menuItem.box.with<attr::BoxLayout::maxHeight>(ReflowUnit { ReflowUnitType::eAbsolute, t.size.menuRow });
		menuItem.box.with<attr::BoxLayout::widthGrow>(1.F);
		theme.addComponentStyle(EditorUiComponentNames::menuItem, ::hg::move(menuItem));

		const auto addMenuIcon = [&](const StringView name_, const engine::color color_) {
			auto icon = surface(color_, t.radius.tabSlot);
			fixedSize(icon, t.size.menuIcon, t.size.menuIcon);
			icon.image.with<attr::ImageStyle::tint>(color_);
			theme.addComponentStyle(name_, ::hg::move(icon));
		};
		addMenuIcon(EditorUiComponentNames::menuIcon, withAlpha(n.n11, 0.75F));
		addMenuIcon(EditorUiComponentNames::menuIconDanger, withAlpha(t.semantic.dangerText, 0.75F));

		auto iconSlot = surface(clear, 0.F);
		fixedSize(iconSlot, t.size.menuIcon, t.size.menuIcon);
		theme.addComponentStyle(EditorUiComponentNames::menuIconSlot, ::hg::move(iconSlot));

		auto rowPad = surface(clear, 0.F);
		fixedSize(rowPad, t.size.menuRowPadX, None);
		theme.addComponentStyle(EditorUiComponentNames::menuRowPad, ::hg::move(rowPad));

		auto rowGap = surface(clear, 0.F);
		fixedSize(rowGap, t.size.menuRowGap, None);
		theme.addComponentStyle(EditorUiComponentNames::menuRowGap, ::hg::move(rowGap));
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
		// Before eInvalid, so invalid wins when both are set.
		field.states.emplace_back(
			layer(StyleStates { eWarning }, None, t.semantic.warning, withAlpha(t.semantic.warning, 0.15F))
		);
		field.states.emplace_back(
			layer(StyleStates { eInvalid }, None, t.semantic.danger, withAlpha(t.semantic.danger, 0.15F))
		);
		auto disabled = layer(StyleStates { eDisable }, withAlpha(n.n2, 0.45F), withAlpha(n.n6, 0.45F));
		disabled.paint.with<attr::PaintStyle::ringWidth>(0.F);
		field.states.emplace_back(::hg::move(disabled));
		// A read-only field sets eDisable and still takes the focus
		field.states.emplace_back(
			layer(StyleStates { eDisable } | StyleStates { eFocus }, None, t.frost.v500, withAlpha(t.frost.v500, 0.18F))
		);
		fixedSize(field, None, t.size.control);
		theme.addComponentStyle(uikit::UikitComponentNames::field, ::hg::move(field));
	}
	{
		using Names = uikit::UikitComponentNames;
		const auto& sz = t.size;

		auto host = ringHost(sz.fieldRingSpace);
		// A field alone in its row fills it, so an empty one does not collapse.
		host.box.with<attr::BoxLayout::widthGrow>(1.F);
		// A long value shrinks and ellipsizes inside its row instead of overflowing it.
		host.box.with<attr::BoxLayout::widthShrink>(1.F);
		fixedSize(host, None, sz.fieldHostHeight);
		theme.addComponentStyle(Names::fieldHost, ::hg::move(host));

		addSpace(theme, clear, Names::fieldPad, sz.fieldPadX, None);

		addSpace(theme, clear, Names::fieldGap, sz.fieldGap, None);

		// The tab starts inside the field border, so its outer corners are that much tighter.
		auto tab = surface(clear, 0.F);
		fixedSize(tab, sz.vectorTabWidth + sz.border, None);
		tab.box.with<attr::BoxLayout::padding>(Padding { sz.border, sz.border, 0.F, sz.border });
		tab.box.with<attr::BoxLayout::heightGrow>(1.F);
		theme.addComponentStyle(Names::vectorTab, ::hg::move(tab));

		const auto tint = [&](const StringView name_, ref<const engine::color> axis_) {
			const auto inner = t.radius.field - sz.border;
			auto style = surface(withAlpha(axis_, 0.18F), 0.F);
			style.paint.with<attr::PaintStyle::borderRadius>(math::fvec4 { inner, 0.F, 0.F, inner });
			style.box.with<attr::BoxLayout::widthGrow>(1.F);
			style.box.with<attr::BoxLayout::heightGrow>(1.F);
			theme.addComponentStyle(name_, ::hg::move(style));
		};
		tint(Names::vectorTabX, t.axis.x);
		tint(Names::vectorTabY, t.axis.y);
		tint(Names::vectorTabZ, t.axis.z);

		theme.addComponentStyle(
			Names::vectorTabText,
			text(font_, t.type.small, TextAlign::eMiddleCenter, n.n12)
		);

		auto link = buttonSurface(sz.vectorLinkSize, clear, None, n.n5, n.n4);
		fixedSize(link, sz.vectorLinkSize, None);
		theme.addComponentStyle(Names::vectorLink, ::hg::move(link));

		auto linkIcon = surface(n.n9, 0.F);
		fixedSize(linkIcon, sz.icon, sz.icon);
		linkIcon.image.with<attr::ImageStyle::tint>(n.n9);
		auto linkIconOn = layer(StyleStates { InteractiveStateFlagBits::eSelected }, t.frost.v400);
		linkIconOn.image.with<attr::ImageStyle::tint>(t.frost.v400);
		linkIcon.states.emplace_back(::hg::move(linkIconOn));
		auto linkIconOff = layer(StyleStates { InteractiveStateFlagBits::eDisable }, dimmed(n.n9));
		linkIconOff.image.with<attr::ImageStyle::tint>(dimmed(n.n9));
		linkIcon.states.emplace_back(::hg::move(linkIconOff));
		theme.addComponentStyle(Names::vectorLinkIcon, ::hg::move(linkIcon));

		// The ellipsis needs a single line, so the value never wraps.
		const auto value = [&](const f32 size_, const u32 ellipsis_, const engine::color color_) {
			auto style = text(font_, size_, TextAlign::eMiddleLeft, color_, ellipsis_, ReflowWrap::eNoWrap);
			style.box.with<attr::BoxLayout::padding>(Padding { 0.F });
			style.text.with<attr::TextStyle::caretColor>(t.frost.v500);
			style.text.with<attr::TextStyle::selectionColor>(withAlpha(t.frost.v500, 0.30F));
			style.text.with<attr::TextStyle::highlightColor>(withAlpha(t.frost.v500, 0.22F));
			style.states.emplace_back(textLayer(StyleStates { InteractiveStateFlagBits::eDisable }, dimmed(color_)));
			return style;
		};

		theme.addComponentStyle(Names::fieldText, value(t.type.base, attr::TextEllipse::end, n.n12));
		// Paths and keys differ at their end, so the head is cut.
		theme.addComponentStyle(Names::fieldMonoText, value(t.type.small, attr::TextEllipse::front, n.n12));
		theme.addComponentStyle(Names::fieldMixedText, value(t.type.base, attr::TextEllipse::end, n.n9));

		auto unit = text(font_, t.type.small, TextAlign::eMiddleRight, n.n9, attr::TextEllipse::off, ReflowWrap::eNoWrap);
		unit.box.with<attr::BoxLayout::padding>(Padding { 0.F });
		unit.box.with<attr::BoxLayout::widthShrink>(0.F);
		unit.states.emplace_back(textLayer(StyleStates { InteractiveStateFlagBits::eDisable }, dimmed(n.n9)));
		// A total at the end of a search field reads as a unit does
		theme.addComponentStyle(Names::searchTrailing, auto(unit));
		theme.addComponentStyle(Names::fieldUnitText, ::hg::move(unit));

		auto caret = text(font_, t.type.small, TextAlign::eMiddleRight, n.n8, attr::TextEllipse::off, ReflowWrap::eNoWrap);
		caret.box.with<attr::BoxLayout::padding>(Padding { 0.F });
		caret.box.with<attr::BoxLayout::widthShrink>(0.F);
		caret.states.emplace_back(textLayer(StyleStates { InteractiveStateFlagBits::eDisable }, dimmed(n.n8)));
		theme.addComponentStyle(Names::dropdownCaret, ::hg::move(caret));

		auto codeLine = text(font_, t.type.small, TextAlign::eMiddleLeft, n.n8, attr::TextEllipse::off, ReflowWrap::eNoWrap);
		codeLine.box.with<attr::BoxLayout::padding>(Padding { 0.F });
		codeLine.box.with<attr::BoxLayout::widthShrink>(0.F);
		codeLine.states.emplace_back(textLayer(StyleStates { InteractiveStateFlagBits::eDisable }, dimmed(n.n8)));
		theme.addComponentStyle(Names::codeLinkLine, ::hg::move(codeLine));

		// One style tints both the placeholder surface and the image, as the tab icon does.
		auto codeIcon = surface(n.n9, t.radius.tabSlot);
		fixedSize(codeIcon, t.size.icon, t.size.icon);
		codeIcon.image.with<attr::ImageStyle::tint>(n.n9);
		auto codeIconOff = layer(StyleStates { InteractiveStateFlagBits::eDisable }, dimmed(n.n9));
		codeIconOff.image.with<attr::ImageStyle::tint>(dimmed(n.n9));
		codeIcon.states.emplace_back(::hg::move(codeIconOff));
		theme.addComponentStyle(Names::codeLinkIcon, ::hg::move(codeIcon));

		auto searchIcon = surface(n.n9, t.radius.tabSlot);
		fixedSize(searchIcon, sz.searchIcon, sz.searchIcon);
		searchIcon.image.with<attr::ImageStyle::tint>(n.n9);
		addImageLayer(searchIcon, StyleStates { InteractiveStateFlagBits::eDisable }, dimmed(n.n9));
		theme.addComponentStyle(Names::searchIcon, ::hg::move(searchIcon));

		theme.addComponentStyle(Names::dropdownList, surface(n.n4, t.radius.popup, n.n6));

		auto listPad = surface(clear, 0.F);
		fixedSize(listPad, sz.dropdownPad, sz.dropdownPad);
		theme.addComponentStyle(Names::dropdownPad, ::hg::move(listPad));

		// No hover fill, the highlight follows the pointer and there must be only one
		auto row = interactive(surface(clear, t.radius.menuItem), clear, n.n4, n.n5, n.n5, None);
		row.box.with<attr::BoxLayout::widthGrow>(1.F);
		fixedSize(row, None, sz.menuRow);
		theme.addComponentStyle(Names::dropdownRow, ::hg::move(row));

		auto rowText = text(font_, t.type.base, TextAlign::eMiddleLeft, n.n12, 1uL, ReflowWrap::eNoWrap);
		rowText.box.with<attr::BoxLayout::padding>(Padding { sz.dropdownTextPadX, 0.F, sz.dropdownTextPadX, 0.F });
		fixedSize(rowText, None, sz.menuRow);
		theme.addComponentStyle(Names::dropdownText, ::hg::move(rowText));

		// The unit part includes the line in front of it
		auto unitColumn = surface(clear, 0.F);
		fixedSize(unitColumn, sz.unitFieldWidth - sz.border, None);
		theme.addComponentStyle(Names::unitFieldUnit, ::hg::move(unitColumn));

		// Inside a unit field the frame draws the field, so the parts lose their ring room and surface
		auto unitPart = surface(clear, 0.F);
		unitPart.box.with<attr::BoxLayout::widthGrow>(1.F);
		unitPart.box.with<attr::BoxLayout::widthShrink>(1.F);
		fixedSize(unitPart, None, sz.control);
		unitPart.box.with<attr::BoxLayout::padding>(Padding { 0.F });
		theme.addComponentStyle(Names::unitFieldPart, ::hg::move(unitPart));

		auto unitWell = surface(clear, 0.F);
		fixedSize(unitWell, None, sz.control);
		theme.addComponentStyle(Names::unitFieldWell, ::hg::move(unitWell));

		// Line and fill stay inside the frame border, which they must not paint over
		auto unitLine = surface(n.n6, 0.F);
		unitLine.states.emplace_back(layer(StyleStates { InteractiveStateFlagBits::eDisable }, withAlpha(n.n6, 0.45F)));
		fixedSize(unitLine, sz.border, sz.control - 2.F * sz.border);
		theme.addComponentStyle(Names::unitFieldLine, ::hg::move(unitLine));

		auto unitFillHost = ringHost(sz.border);
		fixedSize(unitFillHost, None, sz.control);
		// The fill reaches the line and follows the inner corners of the frame on the right
		unitFillHost.box.with<attr::BoxLayout::padding>(Padding { 0.F, sz.border, sz.border, sz.border });
		theme.addComponentStyle(Names::unitFieldFillHost, ::hg::move(unitFillHost));

		const auto inner = t.radius.field - sz.border;
		auto unitFill = surface(clear, 0.F);
		unitFill.paint.with<attr::PaintStyle::borderRadius>(math::fvec4 { 0.F, inner, inner, 0.F });
		unitFill.states.emplace_back(layer(StyleStates { InteractiveStateFlagBits::eFocus }, n.n4));
		fixedSize(unitFill, None, sz.control - 2.F * sz.border);
		theme.addComponentStyle(Names::unitFieldFill, ::hg::move(unitFill));

		auto label = text(font_, t.type.base, TextAlign::eMiddleLeft, n.n10, attr::TextEllipse::end, ReflowWrap::eNoWrap);
		label.text.with<attr::TextStyle::highlightColor>(withAlpha(t.frost.v500, 0.22F));
		// The same above as below, so that the label stays centred
		label.box.with<attr::BoxLayout::padding>(Padding { 0.F, sz.fieldTextDescent, 0.F, sz.fieldTextDescent });
		label.states.emplace_back(textLayer(StyleStates { InteractiveStateFlagBits::eSelected }, n.n12));
		theme.addComponentStyle(Names::fieldLabelText, ::hg::move(label));

		auto changedDot = surface(t.frost.v500, sz.fieldChangedDot * 0.5F);
		fixedSize(changedDot, sz.fieldChangedDot, sz.fieldChangedDot);
		theme.addComponentStyle(Names::fieldChangedDot, ::hg::move(changedDot));

		auto labelGap = surface(clear, 0.F);
		fixedSize(labelGap, sz.fieldLabelGap, None);
		theme.addComponentStyle(Names::fieldLabelGap, ::hg::move(labelGap));

		// A hidden reset is a disabled one; the disabled layer outranks hover and selection.
		auto reset = surface(clear, t.radius.checkbox);
		reset.states.emplace_back(layer(StyleStates { InteractiveStateFlagBits::eHover }, SomeVal<engine::color>(n.n5)));
		reset.states.emplace_back(layer(StyleStates { InteractiveStateFlagBits::eDisable }, SomeVal<engine::color>(clear)));
		theme.addComponentStyle(Names::fieldReset, ::hg::move(reset));

		auto resetText = text(font_, t.type.chip, TextAlign::eMiddleCenter, n.n9, attr::TextEllipse::off, ReflowWrap::eNoWrap);
		resetText.box.with<attr::BoxLayout::padding>(Padding { sz.fieldResetPadX, 0.F, sz.fieldResetPadX, 0.F });
		resetText.box.with<attr::BoxLayout::widthShrink>(0.F);
		resetText.states.emplace_back(textLayer(StyleStates { InteractiveStateFlagBits::eHover }, n.n12));
		resetText.states.emplace_back(textLayer(StyleStates { InteractiveStateFlagBits::eDisable }, withAlpha(n.n9, 0.F)));
		theme.addComponentStyle(Names::fieldResetText, ::hg::move(resetText));

		addSpace(theme, clear, Names::fieldRowControl, 0.F, sz.fieldHostHeight);
		addSpace(theme, clear, Names::fieldRowMessageIndent, sz.fieldRowLabelWidth + sz.fieldRowGap, None);

		auto rowLabel = surface(clear, 0.F);
		fixedSize(rowLabel, sz.fieldRowLabelWidth, sz.fieldHostHeight);
		theme.addComponentStyle(Names::fieldRowLabel, ::hg::move(rowLabel));
		auto rowGap = surface(clear, 0.F);
		fixedSize(rowGap, sz.fieldRowGap, None);
		theme.addComponentStyle(Names::fieldRowGap, ::hg::move(rowGap));
		auto rowPad = surface(clear, 0.F);
		fixedSize(rowPad, sz.fieldRowPadX, None);
		theme.addComponentStyle(Names::fieldRowPad, ::hg::move(rowPad));
		auto message = text(
			font_,
			t.type.small,
			TextAlign::eTopLeft,
			t.semantic.dangerText,
			attr::TextEllipse::off,
			ReflowWrap::eWrap
		);
		// Gap and start count from the field border, the field's ring space lies around it
		const auto topGap = sz.fieldRowMessageGap - sz.fieldRingSpace;
		message.box.with<attr::BoxLayout::padding>(Padding { sz.fieldRingSpace, topGap, 0.F, sz.fieldTextDescent });
		theme.addComponentStyle(Names::fieldRowMessage, ::hg::move(message));
	}
	{
		using Names = EditorUiComponentNames;
		const auto pad = [&](const StringView name_, Padding padding_) {
			auto style = surface(clear, 0.F);
			style.box.with<attr::BoxLayout::padding>(padding_);
			style.box.with<attr::BoxLayout::widthGrow>(1.F);
			theme.addComponentStyle(name_, ::hg::move(style));
		};
		const auto ring = t.size.fieldRingSpace;
		pad(Names::sectionHead, Padding { t.size.sectionMargin, t.size.sectionMarginTop, t.size.sectionMargin, t.size.foldHeadGap });
		// Closed, there is no first row to keep away from
		pad(Names::sectionHeadClosed, Padding { t.size.sectionMargin, t.size.sectionMarginTop, t.size.sectionMargin, 0.F });
		pad(
			Names::sectionContent,
			Padding {
				t.size.sectionPadLeft,
				t.size.sectionPadY,
				t.size.sectionPadRight,
				t.size.sectionPadY
			}
		);
		// The ring's space below, the body around the header would otherwise cut it
		pad(
			Names::advancedHead,
			Padding {
				t.size.advancedMarginX,
				t.size.advancedMarginTop,
				t.size.advancedMarginX,
				ring + t.size.foldHeadGap
			}
		);
		pad(
			Names::advancedHeadClosed,
			Padding { t.size.advancedMarginX, t.size.advancedMarginTop, t.size.advancedMarginX, ring }
		);
		pad(
			Names::advancedContent,
			Padding {
				t.size.advancedPadX,
				t.size.advancedPadY,
				t.size.advancedPadX,
				t.size.advancedPadY
			}
		);

		auto foldSurface = surface(clear, t.radius.field);
		foldSurface.box.with<attr::BoxLayout::widthGrow>(1.F);
		foldSurface.box.with<attr::BoxLayout::heightGrow>(1.F);
		foldSurface.states.emplace_back(
			layer(StyleStates { InteractiveStateFlagBits::eHover }, n.n4, None, None, None)
		);
		foldSurface.states.emplace_back(
			layer(
				StyleStates { InteractiveStateFlagBits::eFocus },
				None,
				None,
				withAlpha(t.frost.v500, t.tint.toggleRing),
				None
			)
		);
		theme.addComponentStyle(Names::foldSurface, ::hg::move(foldSurface));

		const auto label = [&](const StringView name_, ComponentStyle style_, auto hover_) {
			style_.states.emplace_back(textLayer(StyleStates { InteractiveStateFlagBits::eHover }, hover_));
			theme.addComponentStyle(name_, ::hg::move(style_));
		};
		const auto title = [&](auto color_) { return text(font_, t.type.secondary, TextAlign::eMiddleLeft, color_); };
		// no padding, or the glyph is cut inside its narrow slot
		const auto chevron = [&](auto color_) {
			return paddedText(font_, t.type.secondary, TextAlign::eMiddleLeft, color_, Padding {});
		};
		auto sectionTitle = title(n.n11);
		sectionTitle.text.with<attr::TextStyle::highlightColor>(withAlpha(t.frost.v500, 0.22F));
		label(Names::sectionTitle, ::hg::move(sectionTitle), n.n12);
		label(Names::sectionChevron, chevron(n.n8), n.n11);
		label(Names::advancedTitle, title(n.n9), n.n9);
		label(Names::advancedChevron, chevron(n.n9), n.n9);

		{
			auto frame = surface(clear, 0.F);
			fixedSize(frame, t.size.treePopupWidth, t.size.treePopupHeight);
			theme.addComponentStyle(Names::componentTree, ::hg::move(frame));

			auto content = surface(clear, 0.F);
			const auto pad = t.size.treePopupPad;
			content.box.with<attr::BoxLayout::padding>(Padding { pad, pad, pad, pad });
			content.box.with<attr::BoxLayout::widthGrow>(1.F);
			content.box.with<attr::BoxLayout::heightGrow>(1.F);
			theme.addComponentStyle(Names::componentTreeContent, ::hg::move(content));
			addSpace(theme, clear, Names::componentTreeGap, None, t.size.treePopupGap);

			auto glyph = chevron(n.n9);
			fixedSize(glyph, t.size.foldChevron, t.size.listRow);
			theme.addComponentStyle(Names::componentTreeChevron, ::hg::move(glyph));

			const auto line = [&](const StringView name_, auto color_) {
				auto style = text(
					font_,
					t.type.secondary,
					TextAlign::eMiddleLeft,
					color_,
					attr::TextEllipse::end,
					ReflowWrap::eNoWrap
				);
				// `color_` makes the style dependent
				style.box.template with<attr::BoxLayout::padding>(Padding {});
				fixedSize(style, None, t.size.listRow);
				theme.addComponentStyle(name_, ::hg::move(style));
			};
			line(Names::componentTreeLabel, n.n11);
			line(Names::componentTreeDim, n.n9);
			line(Names::componentTreeEmpty, n.n9);
		}
		const auto trailing = [&](const StringView name_) {
			theme.addComponentStyle(
				name_,
				text(font_, t.type.small, TextAlign::eMiddleRight, n.n8, attr::TextEllipse::end)
			);
		};
		trailing(Names::sectionTrailing);
		trailing(Names::advancedHint);

		{
			auto head = surface(clear, 0.F);
			fixedSize(head, None, t.size.islandHeader);
			head.box.with<attr::BoxLayout::padding>(Padding { t.size.headPadX, 0.F, t.size.headPadRight, 0.F });
			theme.addComponentStyle(Names::propertyHead, ::hg::move(head));

			auto headIcon = surface(n.n10, t.radius.tabSlot);
			fixedSize(headIcon, t.size.icon, t.size.icon);
			headIcon.image.with<attr::ImageStyle::tint>(n.n10);
			theme.addComponentStyle(Names::propertyHeadIcon, ::hg::move(headIcon));
		}
		addSpace(theme, clear, Names::propertyHeadGap, t.size.headGap, None);
		theme.addComponentStyle(
			Names::propertyHeadName,
			text(font_, t.type.base, TextAlign::eMiddleLeft, n.n12, attr::TextEllipse::end, ReflowWrap::eNoWrap)
		);
		theme.addComponentStyle(
			Names::propertyHeadType,
			text(font_, t.type.secondary, TextAlign::eMiddleLeft, n.n9, 0u, ReflowWrap::eNoWrap)
		);

		{
			auto margin = surface(clear, 0.F);
			margin.box.with<attr::BoxLayout::padding>(
				Padding { t.size.lockMarginX, 0.F, t.size.lockMarginX, t.size.lockMarginBottom }
			);
			theme.addComponentStyle(Names::lockBar, ::hg::move(margin));

			auto chipRow = surface(clear, 0.F);
			chipRow.box.with<attr::BoxLayout::padding>(
				Padding { t.size.headPadX, 0.F, t.size.headPadX, t.size.chipRowPadBottom }
			);
			theme.addComponentStyle(EditorUiComponentNames::componentChips, ::hg::move(chipRow));

			/* The field holds the room of its ring itself. */
			auto search = surface(clear, 0.F);
			const auto searchPadX = t.size.headPadX - t.size.fieldRingSpace;
			search.box.with<attr::BoxLayout::padding>(
				Padding { searchPadX, 0.F, searchPadX, t.size.searchPadBottom - t.size.fieldRingSpace }
			);
			search.box.with<attr::BoxLayout::widthGrow>(1.F);
			theme.addComponentStyle(EditorUiComponentNames::propertySearch, ::hg::move(search));

			theme.addComponentStyle(
				EditorUiComponentNames::propertySearchEmpty,
				paddedText(
					font_,
					t.type.secondary,
					TextAlign::eMiddleLeft,
					n.n9,
					Padding { t.size.headPadX, t.size.headPadX, t.size.headPadX, t.size.headPadX },
					ReflowWrap::eNoWrap
				)
			);

			auto bar = surface(t.frost.v800, t.radius.lockBar);
			bar.box.with<attr::BoxLayout::padding>(
				Padding { t.size.lockPadX, 0.F, t.size.lockPadX, 0.F }
			);
			theme.addComponentStyle(Names::lockBarSurface, ::hg::move(bar));

			auto barIcon = surface(t.frost.v300, 0.F);
			fixedSize(barIcon, t.size.lockIcon, t.size.lockIcon);
			barIcon.image.with<attr::ImageStyle::tint>(t.frost.v300);
			theme.addComponentStyle(Names::lockBarIcon, ::hg::move(barIcon));
		}
		addSpace(theme, clear, Names::lockBarGap, t.size.lockGap, None);
		{
			// The text pads itself, not the bar: its row clips, and the descenders of the last line need the room.
			auto barText = paddedText(
				font_,
				t.type.small,
				TextAlign::eMiddleLeft,
				t.frost.v300,
				Padding { 0.F, t.size.lockPadY, 0.F, t.size.lockPadY },
				ReflowWrap::eWrap
			);
			barText.box.with<attr::BoxLayout::minHeight>(
				ReflowUnit { ReflowUnitType::eAbsolute, t.size.lockIcon + 2.F * t.size.lockPadY }
			);
			theme.addComponentStyle(Names::lockBarText, ::hg::move(barText));
		}
		addSpace(theme, clear, Names::propertyHeadButtonGap, t.size.headButtonGap, None);

		addSpace(theme, clear, Names::foldGap, t.size.foldGap, None);
		// The slot of the arrow, in the tree and in the fold headers. Closed, it moves the arrow up and keeps its size.
		// Open states a padding too: a restyle leaves what the new style does not name
		const auto lift = t.size.foldArrowClosedLift;
		for (const auto& [name, up] : {
			std::pair { Names::foldChevronSlot, 0.F }, std::pair { Names::foldChevronSlotClosed, lift }
		}) {
			auto slot = surface(clear, 0.F);
			fixedSize(slot, t.size.foldChevron, None);
			slot.box.with<attr::BoxLayout::padding>(Padding { 0.F, -up, 0.F, up });
			theme.addComponentStyle(name, ::hg::move(slot));
		}
		addSpace(theme, clear, Names::componentTreeRowPad, t.size.treeRowPadX, None);
		addSpace(theme, clear, Names::propertyHeadPad, None, t.size.headPadBottom);
		addSpace(theme, clear, Names::sectionFootPad, None, t.size.sectionGapBelow);

		auto line = surface(n.n6, 0.F);
		fixedSize(line, None, t.size.border);
		line.box.with<attr::BoxLayout::widthGrow>(1.F);
		theme.addComponentStyle(Names::sectionLine, ::hg::move(line));
	}
	{
		auto separator = surface(clear, 0.F);
		separator.box.with<attr::BoxLayout::padding>(Padding { t.size.menuSeparatorPadX, t.size.menuSeparatorPadY });
		theme.addComponentStyle(EditorUiComponentNames::menuSpacer, ::hg::move(separator));

		auto line = surface(n.n6, 0.F);
		fixedSize(line, None, t.size.border);
		theme.addComponentStyle("[MenuSpacer] > line"sv, ::hg::move(line));
	}
	theme.addComponentStyle(
		"[Menu] > heading"sv,
		paddedText(font_, t.type.caps, TextAlign::eMiddleLeft, n.n8, Padding {
			t.size.menuRowPadX, t.size.menuHeadingPadTop, t.size.menuRowPadX, t.size.menuHeadingPadBottom
		})
	);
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
		engine::Engine::getEngine()->getModules().getSubModule(editor::EditorUIDepKey)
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
		const auto none = engine::color { 0.F, 0.F, 0.F, 0.F };
		style.text = StyleRule<TextStyleAttributes>::full(
			TextStyleAttributes { font_, size_, 1.F, align_, ellipsis_, wrap_, color_, none, none, none }
		);

		return style;
	}

	ComponentStyle paddedText(
		ref<const TypedAssetGuid<engine::assets::FontAsset>> font_,
		const f32 size_,
		const TextAlign align_,
		ref<const engine::color> color_,
		const Padding padding_,
		const ReflowWrap wrap_
	) {
		auto style = text(font_, size_, align_, color_, 0uL, wrap_);
		style.box.with<attr::BoxLayout::padding>(padding_);

		return style;
	}

	StateLayer textLayer(const StyleStates mask_, ref<const engine::color> color_) {
		auto result = StateLayer { .mask = mask_ };
		result.text.with<attr::TextStyle::color>(color_);

		return result;
	}

	void addImageLayer(ref<ComponentStyle> style_, const StyleStates mask_, ref<const engine::color> tint_) {
		auto state = layer(mask_, tint_);
		state.image.with<attr::ImageStyle::tint>(tint_);
		style_.states.emplace_back(::hg::move(state));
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

	void addSpace(
		ref<Theme> theme_,
		ref<const engine::color> clear_,
		const StringView name_,
		const Opt<f32> width_,
		const Opt<f32> height_
	) {
		auto style = surface(clear_, 0.F);
		fixedSize(style, width_, height_);
		theme_.addComponentStyle(name_, ::hg::move(style));
	}

	ComponentStyle buttonSurface(
		const f32 height_,
		ref<const engine::color> fill_,
		const Opt<engine::color> border_,
		ref<const engine::color> hover_,
		ref<const engine::color> press_
	) {
		using enum InteractiveStateFlagBits;

		auto style = surface(fill_, editorTokens.radius.field, border_);
		fixedSize(style, None, height_);

		style.states.emplace_back(layer(StyleStates { eHover }, hover_));
		style.states.emplace_back(layer(StyleStates { ePress }, press_));
		style.states.emplace_back(layer(StyleStates { eFocus }, None, editorTokens.frost.v500));
		style.states.emplace_back(
			layer(StyleStates { eDisable }, dimmed(fill_), border_.has_value() ? Opt<engine::color> { dimmed(border_.value()) } : None)
		);

		return style;
	}

	ComponentStyle buttonText(
		ref<const TypedAssetGuid<engine::assets::FontAsset>> font_,
		const f32 size_,
		const f32 height_,
		ref<const engine::color> color_,
		ref<const engine::color> hover_
	) {
		using enum InteractiveStateFlagBits;

		auto style = text(font_, size_, TextAlign::eMiddleLeft, color_, 0uL, ReflowWrap::eNoWrap);
		fixedSize(style, None, height_);

		style.states.emplace_back(textLayer(StyleStates { eHover }, hover_));
		style.states.emplace_back(textLayer(StyleStates { eDisable }, dimmed(color_)));

		return style;
	}

	ComponentStyle ringHost(const f32 inset_) {
		auto style = ComponentStyle {};
		// The ring lies outside the box and the row clips it, so the host reserves the ring's width on every side.
		style.box.with<attr::BoxLayout::widthShrink>(0.F);
		style.box.with<attr::BoxLayout::heightShrink>(0.F);
		style.box.with<attr::BoxLayout::padding>(Padding { inset_ });
		style.box.with<attr::BoxLayout::placement>(ReflowPlacement::eMiddleCenter);
		return style;
	}
}
