#pragma once

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/SegmentGroup.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::test {
	/** Items whose line shows the mixed mark. */
	[[nodiscard]] inline Vector<u32> marksOf(ref<const sptr<engine::reflow::uikit::SegmentGroup>> group_) {
		namespace uikit = ::hg::engine::reflow::uikit;

		auto marks = Vector<u32> {};
		const auto& parts = *(*group_->children())[1]->children();
		for (auto index = 0u; 2uz * index + 1uz < parts.size(); ++index) {
			const auto& layers = *parts[2uz * index + 1uz]->children();
			if (layers.size() < 3uz) {
				continue;
			}

			const auto line = Cast<uikit::Surface>((*layers[2]->children())[0]);
			if (line->component == String { uikit::UikitComponentNames::checkboxMixed }) {
				marks.emplace_back(index);
			}
		}
		return marks;
	}
}
