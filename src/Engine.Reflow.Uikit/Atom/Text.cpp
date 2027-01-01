#include "Text.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>
#include <Engine.Common/String/Utf8String.hpp>

import Engine.Assets;
import Engine.Assets.System;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Loader;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Resource;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

/**/

/**
 * TODO: Make replacable to support unit tests for components. Currently this static function kills
 *	most of the testability due to the direct coupling with the engine singleton and graphics interface.
 */
[[nodiscard]] static nmpt<Font> loadFont(cref<TypedAssetGuid<::hg::engine::assets::FontAsset>> guid_);

namespace {
	[[nodiscard]] f32 alignShiftFactorOf(const TextAlign align_) noexcept;
}

/**/

Text::Text() :
	Text(ReflowClassList { "[Text]"sv }, nullptr) {}

Text::Text(mref<ReflowClassList> classList_, mref<SharedPtr<Widget>> parent_) :
	InheritMeta(::hg::move(classList_), ::hg::move(parent_)),
	Atom(
		{},
		{
			BoxLayoutAttributes {
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				0.F, 1.F,
				/**/
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				0.F, 1.F,
				/**/
				Padding { 4.F },
				ReflowPlacement::eMiddleCenter
			}
		},
		{
			TextStyleAttributes {
				TypedAssetGuid<engine::assets::FontAsset> {},
				12.F,
				1.F,
				TextAlign::eTopLeft,
				0uL,
				ReflowWrap::eNone,
				color { 255.F, 255.F, 255.F, 255.F },
				color { 0.F, 0.F, 0.F, 0.F },
				color { 0.F, 0.F, 0.F, 0.F },
				color { 0.F, 0.F, 0.F, 0.F }
			}
		}
	),
	_measureCache() {
	bindAttributeOwner(this);
}

Text::~Text() = default;

string Text::getTag() const noexcept {
	return std::format(R"(Text <{:#x}>)", reinterpret_cast<u64>(this));
}

string Text::getText() const noexcept {
	return getDataAttributes().valueOf<attr::TextData::text>();
}

void Text::setText(cref<string> text_) {
	::hg::discard = getDataAttributes().update<attr::TextData::text>(text_);
}

void Text::onBindingMissing(const StringView slot_, const bool missing_) {
	if (missing_ && slot_ == attr::TextData::text) {
		setText({});
	}
}

void Text::setEditMarks(const Opt<TextEditMarks> marks_) {

	// Before the early return: the text or the box may have changed under unchanged marks
	auto scroll = f32 { 0.F };
	if (marks_.has_value()) {
		if (const auto font = loadFont(getStyleAttributes().valueOf<attr::TextStyle::font>()); font != nullptr) {
			scroll = scrollFor(*font, marks_->caret);
		}
	}

	if (scroll != _scroll) {
		_scroll = scroll;
		markPaintPending();
	}

	/**/

	const auto same = marks_.has_value() == _editMarks.has_value() &&
		(not marks_.has_value() || (marks_->caret == _editMarks->caret && marks_->anchor == _editMarks->anchor));
	if (same) {
		return;
	}

	// Entering or leaving editing changes the measure, moving the marks only the drawing
	const auto toggled = marks_.has_value() != _editMarks.has_value();

	_editMarks = marks_;
	markAsPending(toggled, true);
}

Opt<TextEditMarks> Text::editMarks() const noexcept {
	return _editMarks;
}

bool Text::ellipsizes() const noexcept {
	return not _editMarks.has_value() && getStyleAttributes().valueOf<attr::TextStyle::textEllipse>() != attr::TextEllipse::off;
}

bool Text::highlight(const StringView part_) {

	if (part_ != StringView { _highlight }) {
		_highlight = part_;
		markPaintPending();
	}

	const auto text = StringView { getDataAttributes().valueOf<attr::TextData::text>() };
	return not part_.empty() && findIgnoringCase(text, part_).has_value();
}

StringView Text::highlighted() const noexcept {
	return _highlight;
}

f32 Text::caretOffset(const String::size_type byte_) const {

	const auto& style = getStyleAttributes();

	const auto font = loadFont(style.valueOf<attr::TextStyle::font>());
	if (font == nullptr) {
		return 0.F;
	}

	const auto advanceOf = fontAdvance(*font, style.valueOf<attr::TextStyle::fontSize>());
	return lineShift(*font) + advanceTo(getDataAttributes().valueOf<attr::TextData::text>(), byte_, advanceOf);
}

String::size_type Text::hitIndex(const f32 localX_) const {

	const auto& style = getStyleAttributes();

	const auto font = loadFont(style.valueOf<attr::TextStyle::font>());
	if (font == nullptr) {
		return 0uz;
	}

	const auto advanceOf = fontAdvance(*font, style.valueOf<attr::TextStyle::fontSize>());
	return byteIndexAt(getDataAttributes().valueOf<attr::TextData::text>(), localX_ - lineShift(*font), advanceOf);
}

bool Text::isBreakPoint(char ch_) const noexcept {
	return std::isspace(ch_) || ch_ == '-' || ch_ == '_';
}

math::fvec2 Text::measure1DimText(ref<const reflow::Font> font_) const {

	const auto& data = getDataAttributes();
	const auto& style = getStyleAttributes();

	const auto& text = data.valueOf<attr::TextData::text>();

	/**/

	if (text.empty()) {
		return math::fvec2 { 0.F, 0.F };
	}

	const auto textHash = hasher::fnv1a<StringView> {}(text);

	if (
		_measureCache.textHash == textHash &&
		_measureCache.fontRef == reinterpret_cast<std::uintptr_t>(std::addressof(font_)) &&
		_measureCache.fontSizeRef == style.valueOf<attr::TextStyle::fontSize>()
	) {
		return math::fvec2 { _measureCache.minExtend, _measureCache.freeExtend };
	}

	/**/

	const auto advanceOf = fontAdvance(font_, style.valueOf<attr::TextStyle::fontSize>());

	/**/

	auto sum = f32 { 0.F };
	auto min = f32 { std::numeric_limits<f32>::infinity() };
	auto fwd = f32 { 0.F };
	for (auto offset = String::size_type { 0uz }; offset < text.size();) {

		const auto code = decodeUtf8(text, offset);
		const auto advance = advanceOf(code);
		sum += advance;

		if (code < 0x80u && isBreakPoint(static_cast<char>(code))) {
			min = std::max(min, fwd);
			fwd = 0.F;
			continue;
		}

		fwd += advance;
	}

	/**/

	_measureCache.textRef = reinterpret_cast<std::uintptr_t>(data.valueOf<attr::TextData::text>().data());
	_measureCache.textHash = textHash;
	_measureCache.fontRef = reinterpret_cast<std::uintptr_t>(std::addressof(font_));
	_measureCache.fontSizeRef = style.valueOf<attr::TextStyle::fontSize>();
	_measureCache.minExtend = std::min(min, fwd);
	_measureCache.freeExtend = sum;

	// Note: We set chunkSum to zero to signal the chunked measure to update
	_measureCache.chunkSum = 0.F;

	/**/

	return math::fvec2 { std::min(min, fwd), sum };
}

f32 Text::measure1CrossDimChunked(ref<const reflow::Font> font_, f32 chunkLimit_) const {

	const auto& data = getDataAttributes();
	const auto& style = getStyleAttributes();

	const auto text = data.valueOf<attr::TextData::text>();

	/**/

	if (text.empty()) {
		return 0.F;
	}

	if (
		// Note: This is used as cache buster from the measure 1-dim text
		_measureCache.chunkSum != 0.F &&
		/* The rest of comparisons is actual cache option validation... */
		_measureCache.textRef == reinterpret_cast<std::uintptr_t>(data.valueOf<attr::TextData::text>().data()) &&
		_measureCache.fontRef == reinterpret_cast<std::uintptr_t>(std::addressof(font_)) &&
		_measureCache.fontSizeRef == style.valueOf<attr::TextStyle::fontSize>() &&
		_measureCache.lineSizeRef == style.valueOf<attr::TextStyle::lineHeight>() &&
		_measureCache.chunkLimitRef == chunkLimit_
	) {
		return _measureCache.chunkSum;
	}

	/**/

	const auto advanceOf = fontAdvance(font_, style.valueOf<attr::TextStyle::fontSize>());

	auto lines = text.empty() ? 0uL : 1uL;
	auto lss = f32 { 0.F };
	auto fwd = f32 { 0.F };
	for (auto offset = String::size_type { 0uz }; offset < text.size();) {

		const auto code = decodeUtf8(text, offset);
		const auto advance = advanceOf(code);
		lss += advance;

		if (fwd > 0.F && fwd + lss > chunkLimit_) {
			++lines;
			fwd = 0.F;
		}

		if (code < 0x80u && isBreakPoint(static_cast<char>(code))) {
			fwd += lss;
			lss = 0.F;
		}
	}

	/**/

	_measureCache.lineSizeRef = style.valueOf<attr::TextStyle::lineHeight>();
	_measureCache.chunkLimitRef = chunkLimit_;
	// Note: We set chunkSum to zero to signal the chunked measure to update
	_measureCache.chunkSum = static_cast<f32>(lines) *
		style.valueOf<attr::TextStyle::fontSize>() *
		style.valueOf<attr::TextStyle::lineHeight>();

	/**/

	return static_cast<f32>(lines) * style.valueOf<attr::TextStyle::fontSize>() * style.valueOf<attr::TextStyle::lineHeight>();
}

void Text::render(const ptr<ReflowCommandBuffer> cmd_) {

	const auto& style = getStyleAttributes();

	auto font = loadFont(style.valueOf<attr::TextStyle::font>());
	if (font == nullptr) {
		// Note: Without a font there is nothing to render
		return;
	}

	const auto& data = getDataAttributes();
	const auto& layout = getLayoutAttributes();

	const auto& padding = layout.valueOf<attr::BoxLayout::padding>();
	const auto shift = _layoutState.layoutOffset + math::fvec2 { padding.x, padding.y };
	const auto space = _layoutState.layoutSize - math::fvec2 { padding.x + padding.z, padding.y + padding.w };

	/**/

	// The box may have changed since the marks were set
	if (_editMarks.has_value()) {
		_scroll = scrollFor(*font, _editMarks->caret);
	}

	/**/

	const auto lineScale = style.valueOf<attr::TextStyle::fontSize>() * style.valueOf<attr::TextStyle::lineHeight>();
	// Note: Edit marks and ellipsizing keep the text on one line, which also has to hold the caret of an empty field
	const auto oneLine = _editMarks.has_value() || ellipsizes();
	const auto contentHeight = oneLine ?
		lineScale :
		measure1CrossDimChunked(*font, _layoutState.computeSize.x - padding.x - padding.z);
	const auto alignVertical = verticalAlignOffset(style.valueOf<attr::TextStyle::textAlign>(), space.y, contentHeight);

	const auto alignShiftFactor = alignShiftFactorOf(style.valueOf<attr::TextStyle::textAlign>());

	/**/

	const auto text = StringView { data.valueOf<attr::TextData::text>() };
	const auto advanceOf = fontAdvance(*font, style.valueOf<attr::TextStyle::fontSize>());
	const auto baselineOffset = font->baselineOffset(style.valueOf<attr::TextStyle::fontSize>(), lineScale);

	/**/

	const auto overflow = descenderOverflow(
		space.y,
		alignVertical,
		contentHeight - lineScale + baselineOffset,
		font->descent(style.valueOf<attr::TextStyle::fontSize>())
	);

	// Note: The drawn line of an ellipsizing text, which the marks and the glyphs share
	const auto cutsText = ellipsizes() && advanceTo(text, text.size(), advanceOf) > space.x;
	const auto cut = cutsText ?
		ellipsize(text, style.valueOf<attr::TextStyle::textEllipse>() == attr::TextEllipse::front, space.x, advanceOf) :
		String {};

	// Note: Caret, selection and marks span the line box
	const auto lineTop = shift.y + alignVertical;

	/**/

	// Before the scissor, so a mark keeps its outer pixel at the edges of the box
	// shortcut: a text that wraps gets no mark, mark each line when a wrapped text has to be searched
	const auto highlightColor = style.valueOf<attr::TextStyle::highlightColor>();
	if (not _highlight.empty() && not _editMarks.has_value() && contentHeight <= lineScale && highlightColor.a > 0.F) {

		const auto line = cutsText ? StringView { cut } : text;
		const auto extend = advanceTo(line, line.size(), advanceOf);
		// Floored like the pen in drawText, so a mark meets the glyph edges
		const auto origin = std::floor(shift.x + (space.x - extend) * alignShiftFactor) - shift.x;

		const auto drawMark = [&](const std::pair<f32, f32> span_) {
			const auto [from, to] = markSpanX(span_, origin, space.x);
			if (from < to) {
				cmd_->drawRect(
					{ shift.x + from, lineTop - 1.F },
					{ shift.x + to, lineTop + lineScale + 1.F },
					highlightColor
				);
			}
		};

		visitMarks(line, text, _highlight, advanceOf, drawMark);
	}

	/**/

	const math::Extent2f32 scissor { space.x, space.y + overflow, shift.x, shift.y };
	cmd_->pushIntersectScissor(scissor);

	/**/

	const auto renderTextLine = [&](const String::size_type line_, const StringView segment_, const f32 extend_) {

		const auto alignShift = _editMarks.has_value() ? lineShift(*font) : (space.x - extend_) * alignShiftFactor;
		const auto base = shift + math::fvec2 {
			alignShift, alignVertical + static_cast<f32>(line_) * lineScale + baselineOffset
		};

		cmd_->drawText(
			base,
			segment_,
			*font,
			style.valueOf<attr::TextStyle::fontSize>(),
			style.valueOf<attr::TextStyle::color>()
		);

	};

	/**/

	// Floored like the pen in drawText, so caret and selection meet the glyph edges
	const auto editShift = _editMarks.has_value() ? std::floor(shift.x + lineShift(*font)) - shift.x : 0.F;

	const auto drawSpan = [&](const std::pair<f32, f32> span_, ref<const engine::color> color_) {

		if (span_.first < span_.second && color_.a > 0.F) {
			cmd_->drawRect({ shift.x + span_.first, lineTop }, { shift.x + span_.second, lineTop + lineScale }, color_);
		}

	};

	if (_editMarks.has_value()) {

		const auto [from, to] = std::minmax(_editMarks->caret, _editMarks->anchor);
		drawSpan(
			clipSpanX(editShift + advanceTo(text, from, advanceOf), editShift + advanceTo(text, to, advanceOf), space.x),
			style.valueOf<attr::TextStyle::selectionColor>()
		);
	}

	/**/

	if (cutsText) {

		renderTextLine(0uz, cut, advanceTo(cut, cut.size(), advanceOf));

		// Note: Ellipsizing excludes edit marks, so there is neither selection nor caret to draw
		cmd_->popScissor();
		return;
	}

	/**/

	auto lineIdx = String::size_type { 0uz };
	auto lineStartIdx = String::size_type { 0uz };
	auto lineFwd = f32 { 0.F };
	auto wordStartIdx = String::size_type { 0uz };
	auto wordFwd = f32 { 0.F };

	for (auto offset = String::size_type { 0uz }; offset < text.length();) {

		const auto idx = offset;
		const auto code = decodeUtf8(text, offset);
		const auto advance = advanceOf(code);
		const auto isBreak = code < 0x80u && isBreakPoint(static_cast<char>(code));

		if (not oneLine && lineFwd > 0.F && lineFwd + wordFwd + advance > space.x) {
			renderTextLine(lineIdx, text.substr(lineStartIdx, wordStartIdx - lineStartIdx), lineFwd);

			++lineIdx;
			lineStartIdx = wordStartIdx;
			lineFwd = 0.F;
		}

		/**/

		if (isBreak && wordStartIdx == idx) {
			lineFwd += advance;
			wordFwd = 0.F;
			wordStartIdx = offset;
			continue;
		}

		if (isBreak) {
			lineFwd += wordFwd + advance;
			wordFwd = 0.F;
			wordStartIdx = offset;
			continue;
		}

		wordFwd += advance;
	}

	if (lineFwd > 0.F || wordFwd > 0.F) {
		renderTextLine(lineIdx, text.substr(lineStartIdx), lineFwd + wordFwd);
	}

	/**/

	if (_editMarks.has_value()) {
		drawSpan(
			caretSpanX(editShift + advanceTo(text, _editMarks->caret, advanceOf), space.x),
			style.valueOf<attr::TextStyle::caretColor>()
		);
	}

	/**/

	cmd_->popScissor();
}

void Text::onStyleStatesChanged() {
	Widget::onStyleStatesChanged();

	if (stateHost.expired()) {
		return;
	}

	const AttributeBatch batch { *this };

	if (getEffectiveProvisioner() != None) {
		resolveTextStyle();
	}
}

void Text::cascadeContextChange(bool invalidate_) {
	const AttributeBatch batch { *this };

	if (getEffectiveProvisioner() != None) {
		const auto& context = getEffectiveProvisioner()->getContext();
		theming::resolveStyle<
			BoxLayoutAttributes,
			attr::BoxLayout::minWidth,
			attr::BoxLayout::maxWidth,
			attr::BoxLayout::widthGrow,
			attr::BoxLayout::widthShrink,
			attr::BoxLayout::minHeight,
			attr::BoxLayout::maxHeight,
			attr::BoxLayout::heightGrow,
			attr::BoxLayout::heightShrink,
			attr::BoxLayout::padding,
			attr::BoxLayout::placement
		>(context, _staticClassList, {}, theming::StyleRule<BoxLayoutAttributes> {}, getLayoutAttributes());
		resolveTextStyle();
	}

	/**/

	Widget::cascadeContextChange(invalidate_);
}

PrefetchSizing Text::prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const {

	const auto& box = getLayoutAttributes();
	const auto& style = getStyleAttributes();

	const auto fb = algorithm::PrefetchBox {
		.mainAxis = ReflowAxis::eXAxis,
		.min = algorithm::unitAbsMin(box.valueOf<attr::BoxLayout::minWidth>(), box.valueOf<attr::BoxLayout::minHeight>()),
		.max = algorithm::unitAbsMax(box.valueOf<attr::BoxLayout::maxWidth>(), box.valueOf<attr::BoxLayout::maxHeight>()),
		.gapping = { 0.F, 0.F },
		.padding = box.valueOf<attr::BoxLayout::padding>()
	};
	auto base = algorithm::prefetch(axis_, fb, children());

	// Note: Without a font, the text contributes no measure.
	if (const auto font = loadFont(style.valueOf<attr::TextStyle::font>()); font != nullptr) {
		// An ellipsized or edited text stays on one line and may shrink to nothing instead of growing its parent
		const auto oneLine = _editMarks.has_value() || ellipsizes();

		if (axis_ == ReflowAxis::eXAxis) {

			// TODO: Measure text requirements
			const auto textSizing = measure1DimText(*font);

			base.minSizing.x += oneLine ? 0.F : textSizing.min;
			base.sizing.x += textSizing.max;

		} else {

			const auto chunkLimit = oneLine ?
				std::numeric_limits<f32>::infinity() :
				getLayoutState().computeSize.x - fb.padding.x - fb.padding.z;
			const auto textSizing = measure1CrossDimChunked(*font, chunkLimit);

			base.minSizing.y += textSizing;
			base.sizing.y += textSizing;

		}
	}

	return {
		math::compClamp(fb.min, base.minSizing, fb.max),
		math::compClamp(fb.min, base.sizing, fb.max)
	};
}

PassPrefetchSizing Text::passPrefetchSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) const {

	const auto& box = getLayoutAttributes();
	return {
		algorithm::nextUnit(
			box.valueOf<attr::BoxLayout::minWidth>(),
			box.valueOf<attr::BoxLayout::minHeight>(),
			passState_.referenceSize,
			passState_.prefetchMinSize
		),
		math::compMax(
			algorithm::nextUnit(
				box.valueOf<attr::BoxLayout::minWidth>(),
				box.valueOf<attr::BoxLayout::minHeight>(),
				passState_.referenceSize,
				passState_.prefetchSize
			),
			passState_.prefetchSize
		),
		algorithm::nextUnit(
			box.valueOf<attr::BoxLayout::maxWidth>(),
			box.valueOf<attr::BoxLayout::maxHeight>(),
			passState_.referenceSize,
			algorithm::unitAbsMax(
				box.valueOf<attr::BoxLayout::maxWidth>(),
				box.valueOf<attr::BoxLayout::maxHeight>()
			)
		)
	};
}

math::fvec2 Text::getGrowFactor() const noexcept {
	return {
		getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(),
		getLayoutAttributes().valueOf<attr::BoxLayout::heightGrow>()
	};
}

math::fvec2 Text::getShrinkFactor() const noexcept {
	return {
		getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(),
		getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>()
	};
}

f32 Text::lineShift(ref<const reflow::Font> font_) const {

	const auto& style = getStyleAttributes();
	const auto& padding = getLayoutAttributes().valueOf<attr::BoxLayout::padding>();

	const auto& text = getDataAttributes().valueOf<attr::TextData::text>();
	const auto extend = advanceTo(text, text.size(), fontAdvance(font_, style.valueOf<attr::TextStyle::fontSize>()));
	const auto width = _layoutState.layoutSize.x - padding.x - padding.z;
	const auto factor = alignShiftFactorOf(style.valueOf<attr::TextStyle::textAlign>());

	if (not _editMarks.has_value()) {
		return (width - extend) * factor;
	}

	// An overflowing edited line starts at the left and scrolls, clamped again so a resize leaves no gap
	return std::max(width - extend, 0.F) * factor - std::clamp(_scroll, 0.F, std::max(extend - width, 0.F));
}

f32 Text::scrollFor(ref<const reflow::Font> font_, const String::size_type caret_) const {

	const auto& style = getStyleAttributes();
	const auto& padding = getLayoutAttributes().valueOf<attr::BoxLayout::padding>();

	const auto& text = getDataAttributes().valueOf<attr::TextData::text>();
	const auto advanceOf = fontAdvance(font_, style.valueOf<attr::TextStyle::fontSize>());

	return scrollToCaret(
		_scroll,
		advanceTo(text, caret_, advanceOf),
		advanceTo(text, text.size(), advanceOf),
		_layoutState.layoutSize.x - padding.x - padding.z
	);
}

void Text::resolveTextStyle() {
	// A hosted text resolves onto fresh defaults, so a state removed since the last resolve gives its slots back to the base.
	TextStyleAttributes next {};
	const auto host = stateHost.lock();
	auto& target = host ? next : getStyleAttributes();

	theming::resolveStyle<
		TextStyleAttributes,
		attr::TextStyle::font,
		attr::TextStyle::fontSize,
		attr::TextStyle::lineHeight,
		attr::TextStyle::textAlign,
		attr::TextStyle::textEllipse,
		attr::TextStyle::textWrap,
		attr::TextStyle::color,
		attr::TextStyle::caretColor,
		attr::TextStyle::selectionColor,
		attr::TextStyle::highlightColor
	>(
		getEffectiveProvisioner()->getContext(),
		_staticClassList,
		host ? host->styleStates() | styleStates() : StyleStates {},
		theming::StyleRule<TextStyleAttributes> {},
		target
	);

	if (host) {
		theming::StyleRule<TextStyleAttributes>::full(next).applyTo(getStyleAttributes());
	}
}

f32 Text::verticalAlignOffset(const TextAlign align_, const f32 space_, const f32 content_) noexcept {

	const auto align = static_cast<u8>(align_);

	/* Vertical Align Middle */
	if ((align & 0b1111'0000u) == 0x20u) {
		return (space_ - content_) / 2.F;
	}

	/* Vertical Align Bottom */
	if ((align & 0b1111'0000u) == 0x40u) {
		return space_ - content_;
	}

	/* Vertical Align Top or invalid flag */
	return 0.F;
}

f32 Text::descenderOverflow(
	const f32 space_,
	const f32 alignVertical_,
	const f32 lastBaseline_,
	const f32 descent_
) noexcept {
	return math::clamp(alignVertical_ + lastBaseline_ + descent_ - space_, 0.F, descent_);
}

/**/

nmpt<Font> loadFont(cref<TypedAssetGuid<hg::engine::assets::FontAsset>> guid_) {

	// Note: Without a font (unset guid or no engine) text can neither be measured nor rendered, callers skip it.
	const auto engine = ::hg::engine::Engine::getEngine();
	if (engine == nullptr || static_cast<::hg::AssetGuid>(guid_) == ::hg::invalid_asset_guid) {
		return nullptr;
	}

	const auto asset = ::hg::engine::Assets::get()->getRegistry()->findAssetByGuid(guid_);
	::hg::assertrt(asset != None);

	auto* fontAsset = Cast<::hg::engine::assets::FontAsset>(asset->get());
	return ::hg::engine::ResourceManager::get()->loader().load<engine::assets::FontAsset, engine::graphics::FontResource>(
		std::move(fontAsset),
		engine::graphics::loader::FontLoadOptions {
			.ranges = { std::begin(uiFontRanges), std::end(uiFontRanges) },
			.glyphs = {},
			.fontSizes = { 12uL, 16uL, 24uL }
		}
	)->acquire(engine::resource::ResourceUsageFlag::eAll).mut();
}

/**/

namespace {
	f32 alignShiftFactorOf(const TextAlign align_) noexcept {

		const auto align = static_cast<u8>(align_);
		return
			/* Align Left */
			(align & 0b0000'1110u) == 0x0u ?
			0.F :
			/* Align Center*/
			(align & 0b0000'1111u) == 0x2u ?
			0.5F :
			/* Align Right*/
			(align & 0b0000'1111u) == 0x4u ?
			1.F :
			/* Invalid flag */
			0.F;
	}
}
