#include "pch.h"

/**/

#include <Engine.Common/GuidFormat.hpp>

/**/

#include "ActorFixture.hpp"

import Editor.Agent;
import Editor.Agent.Commands;
import Engine.ACS;
import Engine.Assets;
import Engine.Assets.Database;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Graphics.Components;
import Engine.Level;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	constexpr auto material_guid = AssetGuid { 1uL, 0u, 0u, 0uLL };
	constexpr auto mesh_guid = AssetGuid { 2uL, 0u, 0u, 0uLL };
	constexpr auto texture_guid = AssetGuid { 3uL, 0u, 0u, 0uLL };

	/* Opens the protected members of a handle, which only the asset database fills otherwise. */
	struct HandleAccess :
		AssetHandle {
		static auto guidMember() noexcept { return &HandleAccess::_guid; }

		static auto typeMember() noexcept { return &HandleAccess::_type; }

		static auto refMember() noexcept { return &HandleAccess::_ref; }
	};
}

namespace hg::test {
	class AgentContentReferences :
		public ActorFixture {};

	TEST(AgentReferences, AMaterialRefersToItsTexture) {

		auto material = assets::GraphicsMaterial {
			AssetGuid { material_guid }, StringView { "material" }, assets::AssetReferenceUrl {}, assets::AssetUrl {},
			AssetGuid {}
		};
		material._params.push_back({ {}, "albedo", {}, texture_guid });
		auto references = Vector<Reference> {};

		ASSERT_TRUE(referencesOfAsset(std::addressof(material), SceneScope {}, references));

		ASSERT_EQ(references.size(), 1uLL);
		EXPECT_EQ(references.front().from, encodeGuid4228(material_guid));
		EXPECT_EQ(references.front().to, encodeGuid4228(texture_guid));
		EXPECT_EQ(references.front().via, "parameter");
	}

	TEST_F(AgentContentReferences, ARepeatedRowSurvivesThePageBoundary) {

		auto geometry = assets::StaticGeometry {
			AssetGuid { mesh_guid }, StringView { "mesh" }, assets::AssetReferenceUrl {}, assets::AssetUrl {},
			Vector<fs::Url> {}, AutoArray<AssetGuid>(2uLL, invalid_asset_guid)
		};
		StaticGeometryAssetHandle mesh {};
		mesh.*HandleAccess::guidMember() = geometry.getAssetGuid();
		mesh.*HandleAccess::typeMember() = assets::StaticGeometry::typeId;
		mesh.*HandleAccess::refMember() = Some(static_cast<ref<assets::Asset>>(geometry));
		GraphicsMaterialAssetHandle material {};
		material.*HandleAccess::guidMember() = material_guid;

		const auto actor = _level->addActor(spawnActor<StaticGeometryComponent>());
		auto component = ptr<StaticGeometryComponent> { nullptr };
		for (auto* const entry : actor->getComponents()) {
			component = static_cast<ptr<StaticGeometryComponent>>(entry);
		}
		ASSERT_NE(component, nullptr);
		ASSERT_TRUE(component->setStaticGeometry(mesh));
		component->setInstanceMaterial(0u, material);
		component->setInstanceMaterial(1u, material);

		auto references = Vector<Reference> {};
		ASSERT_TRUE(referencesOfComponent(component, references));
		auto pages = Vector<String> {};
		for (auto after = String {}; pages.size() < 4uLL;) {
			auto out = CommandOutput {};
			writeReferences(out, references, {}, after, 1u);
			pages.push_back(out.toText());
			const auto next = pages.back().find("next: ");
			if (next == String::npos) {
				break;
			}

			after = pages.back().substr(next + 6uLL, pages.back().size() - next - 7uLL);
		}

		const auto from = encodeGuid4228(component->guid());
		const auto materialRow = std::format("{}\t{}\tinstance material\n", from, encodeGuid4228(material_guid));
		const auto meshRow = std::format("{}\t{}\tstatic geometry\n", from, encodeGuid4228(mesh_guid));
		ASSERT_EQ(pages.size(), 3uLL);
		EXPECT_NE(pages[0].find(materialRow), String::npos) << pages[0];
		EXPECT_NE(pages[1].find(materialRow), String::npos) << pages[1];
		EXPECT_NE(pages[2].find(meshRow), String::npos) << pages[2];
	}
}
