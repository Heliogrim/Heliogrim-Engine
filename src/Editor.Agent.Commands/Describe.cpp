#include <Engine.Common/GuidFormat.hpp>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "ReadCommands.hpp"
#include "SceneScope.hpp"
#include "TypeNames.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Engine.ACS;
import Engine.Assets;
import Engine.Assets.Database;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics.Components;
import Engine.Reflect;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	struct DescribeArgs {
		Utf8String id;
		cli::Format format = cli::Format::eText;
	};

	constexpr auto describeCommand = cli::command<DescribeArgs>(
		"describe",
		"Shows the fields of one actor, component or asset.",
		cli::positional<&DescribeArgs::id>("id", "Id of the actor, component or asset."),
		cli::option<&DescribeArgs::format>("format", "Output format.", cli::formats)
	);

	constexpr auto readerNote = StringView { "for a type without a reader only identity and type are shown" };

	void addField(ref<CommandOutput> out_, const StringView field_, const StringView value_);

	[[nodiscard]] String vectorText(ref<const math::fvec3> value_);

	[[nodiscard]] String rotatorText(ref<const math::Rotator> value_);

	void describeActor(ref<CommandOutput> out_, ref<const Actor> actor_);

	void describeComponent(ref<CommandOutput> out_, const ptr<HierarchyComponent> component_);

	void describeAsset(ref<CommandOutput> out_, const ptr<assets::Asset> asset_);

	Result<cli::Outcome, diag::Diagnostic> runDescribe(ref<const DescribeArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerDescribeCommand(ref<CommandRegistry> registry_) {
	registry_.add<describeCommand, &runDescribe>(PermissionLevel::eRead);
}

/**/

namespace {
	void addField(ref<CommandOutput> out_, const StringView field_, const StringView value_) {
		out_.addRow({ field_, value_ });
	}

	String vectorText(ref<const math::fvec3> value_) {
		return std::format("{} {} {}", value_.x, value_.y, value_.z);
	}

	String rotatorText(ref<const math::Rotator> value_) {
		return std::format("pitch {} yaw {} roll {}", value_.pitch(), value_.yaw(), value_.roll());
	}

	void describeActor(ref<CommandOutput> out_, ref<const Actor> actor_) {
		addField(out_, "id", encodeGuid4228(actor_.guid()));
		addField(out_, "type", "Actor");
		addField(out_, "label", actor_.label().text);
		addField(out_, "note", readerNote);
	}

	void describeComponent(ref<CommandOutput> out_, const ptr<HierarchyComponent> component_) {

		addField(out_, "id", encodeGuid4228(component_->guid()));
		addField(out_, "type", typeName(component_->getTypeId()));
		addField(out_, "label", component_->label().text);
		if (const auto owner = component_->getOwner(); owner != nullptr) {
			addField(out_, "actor", encodeGuid4228(owner->guid()));
		}
		if (const auto parent = component_->getParentComponent(); parent != nullptr) {
			addField(out_, "parent", encodeGuid4228(parent->guid()));
		}

		const auto& local = component_->getLocalTransform();
		addField(out_, "local location", vectorText(local.location().into()));
		addField(out_, "local rotation", rotatorText(local.rotator()));
		addField(out_, "local scale", vectorText(local.scale()));
		addField(out_, "universe location", vectorText(component_->getUniverseLocation().into()));
		addField(out_, "universe rotation", rotatorText(component_->getUniverseRotator()));

		if (const auto geometry = Cast<StaticGeometryComponent>(component_); geometry != nullptr) {
			const auto& mesh = geometry->getStaticGeometry();
			if (mesh.isValid()) {
				addField(out_, "static geometry", encodeGuid4228(mesh.getAssetGuid()));
			}
			for (const auto& material : geometry->getInstanceMaterials()) {
				addField(
					out_,
					"instance material",
					material.has_value() ? encodeGuid4228(material->getAssetGuid()) : String { "none" }
				);
			}
		}

		if (const auto light = Cast<DirectionalLightComponent>(component_); light != nullptr) {
			addField(out_, "luminance", vectorText(light->getLuminance()));
			addField(out_, "direction", rotatorText(light->getDirection()));
		}
		addField(out_, "note", readerNote);
	}

	void describeAsset(ref<CommandOutput> out_, const ptr<assets::Asset> asset_) {

		const auto bytes = asset_->getAssetVfsUrl().getAssetPath().asByteSpan();
		addField(out_, "id", encodeGuid4228(asset_->getAssetGuid()));
		addField(out_, "type", typeName(asset_->getTypeId()));
		addField(out_, "name", asset_->getAssetName());
		addField(out_, "path", StringView { bytes.data(), bytes.size() });

		if (const auto texture = Cast<assets::TextureAsset>(asset_); texture != nullptr) {
			const auto& extent = texture->getExtent();
			addField(out_, "extent", std::format("{} {} {}", extent.x, extent.y, extent.z));
			addField(out_, "format", std::format("{}", std::to_underlying(texture->getTextureFormat())));
			addField(out_, "mip levels", std::format("{}", texture->getMipLevelCount()));
		}

		if (const auto mesh = Cast<assets::StaticGeometry>(asset_); mesh != nullptr) {
			addField(out_, "vertices", std::format("{}", mesh->_vertexCount));
			addField(out_, "indices", std::format("{}", mesh->_indexCount));
			addField(out_, "clusters", std::format("{}", mesh->_clusterCount));
			for (const auto& material : mesh->getMeshMaterials()) {
				addField(out_, "material", encodeGuid4228(material));
			}
		}

		if (const auto material = Cast<assets::GraphicsMaterial>(asset_); material != nullptr) {
			addField(out_, "prototype", encodeGuid4228(material->prototype()));
			addField(out_, "parent", encodeGuid4228(material->parent()));
			addField(out_, "overrides", std::format("{}", material->overrides().size()));
		}

		if (const auto level = Cast<assets::LevelAsset>(asset_); level != nullptr) {
			if (const auto url = level->getLevelData().encode(); url.has_value()) {
				addField(out_, "level data", toByteString(*url));
			}
		}
		addField(out_, "note", readerNote);
	}

	Result<cli::Outcome, diag::Diagnostic> runDescribe(ref<const DescribeArgs> args_, ref<CommandOutput> out_) {

		const auto guid = try_decode_guid4228(toByteString(args_.id));
		if (not guid.has_value()) {
			return diag::Diagnostic::error(codes::agt("not-run"), "describe takes an id in guid form");
		}

		const auto id = encodeGuid4228(*guid);

		const auto scope = readScene();

		out_.setColumns({ "field", "value" });
		for (const auto actor : scope.has_value() ? actorsOf(*scope) : Vector<ptr<Actor>> {}) {
			if (encodeGuid4228(actor->guid()) == id) {
				describeActor(out_, *actor);
				return cli::Outcome::eOk;
			}

			for (const auto component : actor->getComponents()) {
				if (encodeGuid4228(component->guid()) == id) {
					describeComponent(out_, component);
					return cli::Outcome::eOk;
				}
			}
		}

		if (const auto assetModule = Assets::get(); assetModule.has_value()) {
			const auto asset = assetModule->getRegistry()->findAssetByGuid(AssetGuid { *guid });
			if (asset.has_value()) {
				describeAsset(out_, asset->get());
				return cli::Outcome::eOk;
			}
		}

		return diag::Diagnostic::error(codes::agt("not-run"), "no actor, component or asset has this id");
	}
}
