#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::import {
	enum class FieldType : u8 {
		eBool,
		eEnum,
		eIntRange,
		eFloatRange,
		eAxis,
		eUnit,
		eString
	};

	using SettingValue = Variant<bool, s64, f64, String>;

	struct Field {
		StringView id;
		FieldType type;
		SettingValue defaultValue;
		s64 minInt = 0;
		s64 maxInt = 0;
		f64 minFloat = 0.;
		f64 maxFloat = 0.;
		Vector<StringView> enumValues;
	};

	struct SettingsSchema {
		Vector<Field> fields;
	};
}
