#include "pch.h"

/**/

import Editor.Import;
import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace ImportNeutralScene {
	TEST(NeutralScene, DefaultNodeRotationIsIdentity) {
		// a zero quaternion annihilates the product (glm angle extraction hides it), identity preserves it
		const auto q = math::quaternion::euler(math::vec3 { 0.5F, 0.F, 0.F });
		EXPECT_NEAR((Node {}.rotation * q).pitch(), 0.5F, 1e-5F);
	}
}
