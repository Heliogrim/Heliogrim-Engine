#include "Text.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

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
				color { 255.F, 255.F, 255.F, 255.F }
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
	if (getDataAttributes().update<attr::TextData::text>(text_)) {
		markAsPending(true, true);
	}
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

	const auto fss { font_.nextFontSize(static_cast<u32>(style.valueOf<attr::TextStyle::fontSize>())) };
	const auto fontScale { style.valueOf<attr::TextStyle::fontSize>() / static_cast<float>(fss) };

	/**/

	auto sum = f32 { 0.F };
	auto min = f32 { std::numeric_limits<f32>::infinity() };
	auto fwd = f32 { 0.F };
	for (const auto& ch : text) {

		const auto* const glyph = font_.glyph(static_cast<u32>(ch), fss);
		sum += glyph->_advance * fontScale;

		if (isBreakPoint(ch)) {
			min = std::max(min, fwd);
			fwd = 0.F;
			continue;
		}

		fwd += glyph->_advance * fontScale;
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

	const auto fss { font_.nextFontSize(static_cast<u32>(style.valueOf<attr::TextStyle::fontSize>())) };
	const auto fontScale { style.valueOf<attr::TextStyle::fontSize>() / static_cast<float>(fss) };

	auto lines = text.empty() ? 0uL : 1uL;
	auto lss = f32 { 0.F };
	auto fwd = f32 { 0.F };
	for (const auto& ch : text) {

		const auto* const glyph = font_.glyph(static_cast<u32>(ch), fss);
		const auto advance = glyph->_advance * fontScale;
		lss += advance;

		if (fwd > 0.F && fwd + lss > chunkLimit_) {
			++lines;
			fwd = 0.F;
		}

		if (isBreakPoint(ch)) {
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

void Text::onAttachDataWatcher(ref<DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::TextData::text>() != nullptr) {
		watcher_.attach(this, getDataAttributes().get<attr::TextData::text>());
	}
}

void Text::onDetachDataWatcher(ref<DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::TextData::text>() != nullptr) {
		watcher_.detach(getDataAttributes().get<attr::TextData::text>());
	}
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

	const auto align = static_cast<u8>(style.valueOf<attr::TextStyle::textAlign>());

	const auto contentHeight = measure1CrossDimChunked(*font, _layoutState.computeSize.x - padding.x - padding.z);
	const auto alignVertical = verticalAlignOffset(style.valueOf<attr::TextStyle::textAlign>(), space.y, contentHeight);

	const auto alignShiftFactor =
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

	/**/

	const auto text = StringView { data.valueOf<attr::TextData::text>() };
	const auto fss { font->nextFontSize(static_cast<u32>(style.valueOf<attr::TextStyle::fontSize>())) };
	const auto fontScale = style.valueOf<attr::TextStyle::fontSize>() / static_cast<f32>(fss);
	const auto lineScale = style.valueOf<attr::TextStyle::fontSize>() * style.valueOf<attr::TextStyle::lineHeight>();
	const auto baselineOffset = font->baselineOffset(style.valueOf<attr::TextStyle::fontSize>(), lineScale);

	/**/

	const auto overflow = descenderOverflow(
		space.y,
		alignVertical,
		contentHeight - lineScale + baselineOffset,
		font->descent(style.valueOf<attr::TextStyle::fontSize>())
	);

	const math::Extent2f32 scissor { space.x, space.y + overflow, shift.x, shift.y };
	cmd_->pushIntersectScissor(scissor);

	/**/

	const auto renderTextLine = [&](const u16 line_, const u16 start_, const u16 end_, const f32 extend_) {

		const auto alignShift = (space.x - extend_) * alignShiftFactor;
		const auto base = shift + math::fvec2 {
			alignShift, alignVertical + static_cast<f32>(line_) * lineScale + baselineOffset
		};

		cmd_->drawText(
			base,
			StringView { text.substr(start_, end_ - start_) },
			*font,
			style.valueOf<attr::TextStyle::fontSize>(),
			style.valueOf<attr::TextStyle::color>()
		);

	};

	/**/

	auto lineIdx = u16 { 0uL };
	auto lineStartIdx = u16 { 0uL };
	auto lineFwd = f32 { 0.F };
	auto wordStartIdx = u16 { 0uL };
	auto wordFwd = f32 { 0.F };

	for (size_t idx = 0uLL; idx < text.length(); ++idx) {

		const auto ch = text[idx];
		const auto* const glyph = font->glyph(static_cast<u32>(ch), fss);

		if (glyph == nullptr) {
			continue;
		}

		const auto advance = glyph->_advance * fontScale;
		if (lineFwd > 0.F && lineFwd + wordFwd + advance > space.x) {
			renderTextLine(lineIdx, lineStartIdx, wordStartIdx, lineFwd);

			++lineIdx;
			lineStartIdx = wordStartIdx;
			lineFwd = 0.F;
		}

		/**/

		if (isBreakPoint(ch) && wordStartIdx == idx) {
			lineFwd += advance;
			wordFwd = 0.F;
			wordStartIdx = idx + 1;
			continue;
		}

		if (isBreakPoint(ch)) {
			lineFwd += wordFwd + advance;
			wordFwd = 0.F;
			wordStartIdx = idx + 1;
			continue;
		}

		wordFwd += advance;
	}

	if (lineFwd > 0.F || wordFwd > 0.F) {
		renderTextLine(lineIdx, lineStartIdx, text.length(), lineFwd + wordFwd);
	}

	if (not style.valueOf<attr::TextStyle::textEllipse>()) {
		// TODO: Handle text ellipsing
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
		if (axis_ == ReflowAxis::eXAxis) {

			// TODO: Measure text requirements
			const auto textSizing = measure1DimText(*font);

			base.minSizing.x += textSizing.min;
			base.sizing.x += textSizing.max;

		} else {

			const auto textSizing = measure1CrossDimChunked(*font, getLayoutState().computeSize.x - fb.padding.x - fb.padding.z);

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
		attr::TextStyle::color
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
			.ranges = { BasicLatin, Latin1Supplement },
			.glyphs = {},
			.fontSizes = { 12uL, 16uL, 24uL }
		}
	)->acquire(engine::resource::ResourceUsageFlag::eAll).mut();
}
