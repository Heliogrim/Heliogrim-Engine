#include "pch.h"

/**/

import Editor.Import;
import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace ImportPartKey {
	namespace {
		u32 addNode(ref<NeutralScene> s_, const String name_, const u32 parent_) {
			s_.nodes.push_back(Node { .name = name_, .parent = parent_ });
			return static_cast<u32>(s_.nodes.size() - 1uz);
		}

		String meshKey(ref<NeutralScene> s_, const u32 node_) {
			s_.meshes.push_back(Mesh { .name = "m" });
			auto nodes = Vector<u32>(s_.meshes.size(), noIndex);
			nodes.back() = node_;
			return makePartKeys(PartKind::eMesh, s_, nodes).back();
		}
	}

	TEST(PartKey, NodePath) {
		auto s = NeutralScene {};
		const auto root = addNode(s, "Root", noParent);
		const auto spruce = addNode(s, "Spruce", root);
		const auto leaf = addNode(s, "SM_Spruce", spruce);
		EXPECT_EQ(meshKey(s, leaf), "mesh:/Root/Spruce/SM_Spruce");
	}

	TEST(PartKey, HashNamesAreEscapedAwayFromGeneratedSegments) {
		auto s = NeutralScene {};
		const auto root = addNode(s, "Root", noParent);
		const auto merged = addNode(s, "#merged", root);
		EXPECT_EQ(meshKey(s, merged), "mesh:/Root/##merged");
	}

	TEST(PartKey, EmptyNameUsesSiblingIndex) {
		auto s = NeutralScene {};
		const auto root = addNode(s, "Root", noParent);
		addNode(s, "A", root);
		addNode(s, "B", root);
		const auto third = addNode(s, "", root);
		EXPECT_EQ(meshKey(s, third), "mesh:/Root/#2");
	}

	TEST(PartKey, RepeatedNameUsesSiblingIndex) {
		auto s = NeutralScene {};
		const auto root = addNode(s, "Root", noParent);
		const auto a = addNode(s, "Rock", root);
		const auto b = addNode(s, "Rock", root);
		EXPECT_EQ(meshKey(s, a), "mesh:/Root/#0");
		EXPECT_EQ(meshKey(s, b), "mesh:/Root/#1");
	}

	TEST(PartKey, StableWhenSiblingAdded) {
		auto a = NeutralScene {};
		const auto rootA = addNode(a, "Root", noParent);
		const auto spruceA = addNode(a, "Spruce", rootA);

		auto b = NeutralScene {};
		const auto rootB = addNode(b, "Root", noParent);
		addNode(b, "Tree", rootB);
		const auto spruceB = addNode(b, "Spruce", rootB);

		EXPECT_EQ(meshKey(a, spruceA), meshKey(b, spruceB));
	}

	TEST(PartKey, NodelessMeshDiffersFromRootNode) {
		auto s = NeutralScene {};
		const auto foo = addNode(s, "Foo", noParent);
		s.meshes.push_back(Mesh { .name = "Foo" });
		s.meshes.push_back(Mesh { .name = "Bar" });
		const auto nodes = std::array<u32, 2> { noIndex, foo };
		const auto keys = makePartKeys(PartKind::eMesh, s, nodes);
		EXPECT_NE(keys[0], keys[1]);
		EXPECT_EQ(keys[0], "mesh:#/Foo");
	}

	TEST(PartKey, MaterialKeyByName) {
		auto s = NeutralScene {};
		s.materials.push_back(Material { .name = "Steel" });
		EXPECT_EQ(makePartKeys(PartKind::eMaterial, s, {}).front(), "material:/Steel");
	}
}
