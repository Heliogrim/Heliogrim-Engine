#include "GeometrySettings.hpp"

import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg;

SettingsSchema hg::editor::import::makeGeometrySchema() {
	auto schema = SettingsSchema {};
	schema.fields.push_back(Field {
		.id = "upAxis", .type = FieldType::eAxis, .defaultValue = SettingValue { String { "keep" } },
		.enumValues = { "keep", "+X", "+Y", "+Z" }
	});
	schema.fields.push_back(Field {
		.id = "unitScale", .type = FieldType::eFloatRange, .defaultValue = SettingValue { 1.0 }, .minFloat = 1e-6, .maxFloat = 1e6
	});
	schema.fields.push_back(Field {
		.id = "pivot", .type = FieldType::eEnum, .defaultValue = SettingValue { String { "source" } },
		.enumValues = { "source", "center", "bottom" }
	});
	schema.fields.push_back(Field {
		.id = "partsMode", .type = FieldType::eEnum, .defaultValue = SettingValue { String { "perMesh" } },
		.enumValues = { "merge", "perMesh", "byHierarchy" }
	});
	schema.fields.push_back(Field {
		.id = "normals", .type = FieldType::eEnum, .defaultValue = SettingValue { String { "fromFile" } },
		.enumValues = { "fromFile", "recompute" }
	});
	schema.fields.push_back(Field {
		.id = "normalAngle", .type = FieldType::eFloatRange, .defaultValue = SettingValue { 60.0 }, .minFloat = 0.0, .maxFloat = 180.0
	});
	schema.fields.push_back(Field {
		.id = "tangents", .type = FieldType::eEnum, .defaultValue = SettingValue { String { "fromFile" } },
		.enumValues = { "fromFile", "recompute" }
	});
	schema.fields.push_back(Field { .id = "bakeNodeTransform", .type = FieldType::eBool, .defaultValue = SettingValue { true } });
	schema.fields.push_back(Field { .id = "foldCollision", .type = FieldType::eBool, .defaultValue = SettingValue { true } });
	schema.fields.push_back(Field { .id = "foldLods", .type = FieldType::eBool, .defaultValue = SettingValue { true } });
	return schema;
}
