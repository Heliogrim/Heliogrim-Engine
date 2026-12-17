#include "pch.h"

/**/

#include <Editor.UI.Theme/EditorTokens.hpp>

import Engine.Common;
import Engine.Graphics;

using namespace hg;

namespace hg::test {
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
}
