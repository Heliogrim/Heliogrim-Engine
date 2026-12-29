#pragma once

#include <Engine.Assets.Type/Font/GlyphCode.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
    struct GlyphRange {
        GlyphCode begin;
        GlyphCode end;
    };

    constexpr GlyphRange BasicLatin { 0x0020, 0x007F };
    constexpr GlyphRange Latin1Supplement { 0x00A0, 0x00FF };
    constexpr GlyphRange LatinExtA { 0x0100, 0x017F };
    constexpr GlyphRange LatinExtB { 0x0180, 0x024F };

    /**/

    constexpr GlyphRange Spacing { 0x02B0, 0x02FF };

    /**/

    constexpr GlyphRange NumberForms { 0x2150, 0x218F };
    constexpr GlyphRange Arrows { 0x2190, 0x21FF };
    constexpr GlyphRange MathOps { 0x2200, 0x22FF };
    constexpr GlyphRange MiscTech { 0x2300, 0x23FF };
	constexpr GlyphRange SmallTriangleDown { 0x25BE, 0x25BF };
	constexpr GlyphRange SingleRightAngleQuote { 0x203A, 0x203B };

    /**/

	// What the UI font loads, a character outside is drawn as '?'
	constexpr GlyphRange uiFontRanges[] { BasicLatin, Latin1Supplement, SmallTriangleDown, SingleRightAngleQuote };
}
