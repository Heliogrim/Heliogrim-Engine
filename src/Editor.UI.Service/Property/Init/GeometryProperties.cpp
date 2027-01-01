#include "GeometryProperties.hpp"

/**/

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/String/Utf8String.hpp>

#include "../PropertyFields.hpp"
#include "../PropertyRows.hpp"
#include "../PropertyService.hpp"

import Editor.UI;
import Engine.ACS;
import Engine.Assets;
import Engine.Assets.Database;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Logging;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Heliogrim;
import std;

using namespace hg::editor::ui::service;
using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace {
	/* What an asset text depends on; a rename of a loaded asset shows only once one of these changes. */
	struct AssetState {
		[[nodiscard]] bool operator==(ref<const AssetState>) const = default;

		AssetGuid guid {};
		bool valid = false;
		bool loaded = false;
	};

	[[nodiscard]] AssetState stateOf(ref<const AssetHandle> handle_);

	[[nodiscard]] String guidOrEmpty(ref<const AssetState> state_);

	template <class Handle_>
	[[nodiscard]] String nameOrGuid(ref<const AssetState> state_);

	/** Item title: the asset name, else its storage url; falls back to the guid when the url is not valid UTF-8. */
	[[nodiscard]] String assetTitle(
		const StringView name_, ref<const assets::AssetReferenceUrl> url_, ref<const AssetGuid> guid_
	);

	/** Lists the assets of Asset_; a pick after the selection changed is dropped. */
	template <class Asset_, class Write_>
	void bindAssetMenu(ref<InputSelect> input_, ref<const sptr<PropertyTarget>> target_, Write_ write_);

	/**/

	[[nodiscard]] sptr<Widget> makeSkyboxRows(ref<const PropertyContext> context_);

	[[nodiscard]] sptr<Widget> makeMeshRows(ref<const PropertyContext> context_);

	[[nodiscard]] u16 materialSlotCount(ref<const StaticGeometryComponent> component_);

	[[nodiscard]] sptr<Widget> makeMaterialSlot(ref<const PropertyContext> context_, const u16 index_);
}

namespace hg::editor::ui::service {
	void registerGeometryProperties(ref<PropertyService> service_) {
		service_.registerProperty(
			{
				.debugName = "Skybox Component :: Geometry",
				.section = "Skybox",
				.selector = ComponentTypeId { SkyboxComponent::typeId },
				.view = &makeSkyboxRows
			}
		);

		service_.registerProperty(
			{
				.debugName = "Static Geometry Component",
				.section = "Mesh",
				.selector = ComponentTypeId { StaticGeometryComponent::typeId },
				.view = &makeMeshRows
			}
		);
	}
}

/**/

namespace {
	AssetState stateOf(ref<const AssetHandle> handle_) {
		return AssetState {
			.guid = handle_.getAssetGuid(),
			.valid = handle_.isValid(),
			.loaded = handle_.getAssetRef<>().has_value()
		};
	}

	String guidOrEmpty(ref<const AssetState> state_) {
		return state_.valid ? encodeGuid4228(state_.guid) : String {};
	}

	template <class Handle_>
	[[nodiscard]] String nameOrGuid(ref<const AssetState> state_) {
		if (state_.loaded && IsAssetsAvailable()) {
			const auto handle = Heliogrim::assets().find<Handle_>(state_.guid).value;
			const auto asset = handle.getAssetRef();
			if (asset.has_value() && not asset->getAssetName().empty()) {
				return String { asset->getAssetName() };
			}
		}

		return encodeGuid4228(state_.guid);
	}

	String assetTitle(const StringView name_, ref<const assets::AssetReferenceUrl> url_, ref<const AssetGuid> guid_) {
		if (not name_.empty()) {
			return String { name_ };
		}

		const auto encoded = url_.encode();
		if (not encoded.has_value()) {
			IM_CORE_WARN("Failed to encode an asset storage url as UTF-8; using the asset guid as title.");
			return encodeGuid4228(guid_);
		}

		return toByteString(*encoded);
	}

	template <class Asset_, class Write_>
	void bindAssetMenu(ref<InputSelect> input_, ref<const sptr<PropertyTarget>> target_, Write_ write_) {
		::hg::discard = input_.onSelectMenu(
			[target = target_, write_](ref<const SelectMenuEvent> event_) {
				auto& builder = event_.builder;
				const auto key = target->key();

				const auto& assetRegistry =
					static_cast<ref<const assets::AssetRegistry>>(*Assets::get()->getRegistry());
				auto found = Vector<nmpt<assets::Asset>> {};
				assetRegistry.findAssetsByType(::hg::refl::TypeId<Asset_>(), found);

				for (const auto& asset : found) {
					const auto name = asset->getAssetName();
					const auto& url = asset->getAssetStorageUrl();

					auto item = builder.addItem(encodeGuid4228(asset->getAssetGuid()));
					item.setTitle(assetTitle(name, url, asset->getAssetGuid()));
					item.setAction(
						[target, key, write_, guid = asset->getAssetGuid()] {
							::hg::discard = target->template edit<StaticGeometryComponent>(
								key,
								[&](ref<StaticGeometryComponent> subject_) { write_(subject_, guid); }
							);
							return true;
						}
					);
				}

				return EventResponse::eHandled;
			}
		);
	}

	/**/

	sptr<Widget> makeSkyboxRows(ref<const PropertyContext> context_) {
		auto rows = makeRows();

		/* A sky asset is read only once, so the fields have no default either. */
		const auto addAsset = [&](const StringView label_, auto read_) {
			const auto input = uikit::makeInputText();
			bindSlot<attr::InputData::value>(
				*input,
				context_.target->read<SkyboxComponent>(hg::move(read_)) | map(guidOrEmpty)
			);
			input->setReadOnly(true);
			const auto row = uikit::makeFieldRow(label_, input);
			explain(context_, row, "The sky is loaded once, a new asset would not show.");
			rows->addChild(row);
		};
		addAsset(
			"Mesh",
			[](ref<const SkyboxComponent> subject_) { return stateOf(subject_.getSkyboxGeometry()); }
		);
		addAsset(
			"Material",
			[](ref<const SkyboxComponent> subject_) { return stateOf(subject_.getSkyboxMaterial()); }
		);

		return rows;
	}

	sptr<Widget> makeMeshRows(ref<const PropertyContext> context_) {
		const auto& target_ = context_.target;
		auto rows = makeRows();

		const auto input = makeInputSelect();
		bindSlot<attr::InputData::value>(
			*input,
			target_->read<StaticGeometryComponent>(
				[](ref<const StaticGeometryComponent> subject_) { return stateOf(subject_.getStaticGeometry()); }
			) | map(nameOrGuid<StaticGeometryAssetHandle>)
		);
		bindAssetMenu<assets::StaticGeometry>(
			*input,
			target_,
			[](ref<StaticGeometryComponent> subject_, ref<const AssetGuid> guid_) {
				const auto result = Heliogrim::assets().find<StaticGeometryAssetHandle>(guid_);
				::hg::discard = subject_.setStaticGeometry(result.value);
			}
		);
		rows->addChild(uikit::makeFieldRow("Mesh", input));

		const auto slots = make_sptr<uikit::FilterColumn>();
		/* A list has no gap of its own, its rows keep the one of the rows around them. */
		slots->set<attr::FlexLayout::rowGap>(rows->get<attr::FlexLayout::rowGap>());
		uikit::bindChildren(
			*slots,
			listOf(
				target_->read<StaticGeometryComponent>(materialSlotCount) | map(
					[](const u16 count_) {
						auto indices = Vector<u16> {};
						for (auto idx = u16 { 0u }; idx < count_; ++idx) {
							indices.emplace_back(idx);
						}
						return indices;
					}
				),
				IdentityFn {}
			),
			[context = context_](ref<const u16> index_, ref<const sptr<::hg::engine::reflow::Signal<u16>>>) {
				return makeMaterialSlot(context, index_);
			}
		);
		rows->addChild(slots);

		return rows;
	}

	/**/

	u16 materialSlotCount(ref<const StaticGeometryComponent> component_) {
		const auto& handle = component_.getStaticGeometry();
		if (not handle.isValid()) {
			return 0u;
		}

		const auto asset = handle.getAssetRef();
		return asset.has_value() ? asset->getMeshMaterialCount() : u16 { 0u };
	}

	sptr<Widget> makeMaterialSlot(ref<const PropertyContext> context_, const u16 index_) {
		const auto& target_ = context_.target;
		const auto label = std::format("Material {}", index_ + 1);
		auto text = target_->read<StaticGeometryComponent>(
			[index_](ref<const StaticGeometryComponent> subject_) {
				const auto& materials = subject_.getInstanceMaterials();
				if (index_ >= materials.size() || materials[index_] == None) {
					return AssetState {};
				}

				return stateOf(*materials[index_]);
			}
		) | map(
			[](ref<const AssetState> state_) {
				return state_.valid ? nameOrGuid<GraphicsMaterialAssetHandle>(state_) : String { "Unset" };
			}
		);

		if (index_ != 0u) {
			const auto value = uikit::makeInputText();
			bindSlot<attr::InputData::value>(*value, hg::move(text));
			value->setReadOnly(true);
			const auto row = uikit::makeFieldRow(label, value);
			explain(context_, row, "Only the first material can be changed for now.");
			return row;
		}

		auto input = makeInputSelect();
		bindSlot<attr::InputData::value>(*input, hg::move(text));
		bindAssetMenu<assets::GraphicsMaterial>(
			*input,
			target_,
			[index_](ref<StaticGeometryComponent> subject_, ref<const AssetGuid> guid_) {
				// The geometry of the same subject may have changed since the menu opened
				if (index_ >= materialSlotCount(subject_)) {
					return;
				}

				const auto result = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(guid_);
				subject_.setInstanceMaterial(index_, result.value);
			}
		);
		return uikit::makeFieldRow(label, input);
	}
}
