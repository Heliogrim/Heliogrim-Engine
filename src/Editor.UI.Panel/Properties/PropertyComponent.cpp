#include "PropertyComponent.hpp"

import Engine.Common;
import std;

using namespace hg::editor::ui;
using namespace hg;

String editor::ui::chipLabelOf(ref<const PropertyComponent> component_) {

	auto label = component_.name;
	if (label.empty()) {
		label = component_.type;

	} else if (label != component_.type) {
		label += " \u00B7 ";
		label += component_.type;
	}

	if (component_.number != 0u) {
		label += std::format(" {}", component_.number);
	}
	return label;
}
