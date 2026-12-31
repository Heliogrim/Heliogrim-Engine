#include "PropertySection.hpp"

import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::editor::ui;
using namespace hg;

StringView editor::ui::titleSuffixOf(ref<const PropertySection> section_) {

	if (section_.sameTitleTotal < 2u || section_.target.serial == engine::acs::invalidSerial) {
		return {};
	}

	const auto typeName = service::componentTypeName(section_.componentType);
	return typeName == StringView { section_.property->section } ? StringView {} : typeName;
}
