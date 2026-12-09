#include "ImportPipeline.hpp"

import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	template <typename Part_>
	Vector<u32> erasePartsIf(ref<Vector<Part_>> parts_, ref<const Vector<bool>> drop_);
	u32 remapped(ref<const Vector<u32>> map_, const u32 index_);
	template <typename Parts_>
	Vector<bool> flagged(ref<const Parts_> parts_, ref<const DenseSet<PartKey>> rejected_);
	template <typename Parts_>
	void assignKeys(ref<Vector<Parts_>> parts_, ref<const Vector<PartKey>> keys_);
	void fillKeys(ref<NeutralScene> scene_);
	void removeRejected(ref<NeutralScene> scene_, ref<const DenseSet<PartKey>> rejected_);
}

void ImportPipeline::add(mref<ImportStep> step_) {
	const auto at = std::ranges::upper_bound(_steps, step_.order, std::less<> {}, &ImportStep::order);
	_steps.insert(at, std::move(step_));
}

Result<void, engine::diag::Diagnostic> ImportPipeline::run(
	ref<NeutralScene> scene_,
	ref<const ImportSettings> settings_,
	const StringView source_,
	const Opt<AssetGuid> defaultMaterial_,
	ref<engine::diag::DiagnosticSink> sink_,
	ptr<const DenseMap<PartKey, DenseMap<String, Override>>> overrides_
) const {
	fillKeys(scene_);
	for (const auto& step : _steps) {
		auto ctx = StepContext {
			.sink = sink_,
			.source = source_,
			.defaultMaterial = defaultMaterial_,
			.overrides = overrides_,
			.scene = scene_
		};
		step.run(scene_, settings_, ctx);
		removeRejected(scene_, ctx.rejected);
		if (not ctx.fatal.empty()) {
			return Unexpected<engine::diag::Diagnostic> { std::move(ctx.fatal) };
		}
	}
	return {};
}

/**/

namespace {
	/**
	 * Drops the flagged entries of `parts_` and returns the old-to-new index map (`noIndex` for dropped ones).
	 */
	template <typename Part_>
	Vector<u32> erasePartsIf(ref<Vector<Part_>> parts_, ref<const Vector<bool>> drop_) {
		auto map = Vector<u32>(parts_.size(), noIndex);
		auto next = u32 { 0 };
		for (auto i = 0uz; i < parts_.size(); ++i) {
			if (not drop_[i]) {
				map[i] = next;
				if (next != i) {
					parts_[next] = std::move(parts_[i]);
				}
				++next;
			}
		}
		parts_.resize(next);
		return map;
	}

	u32 remapped(ref<const Vector<u32>> map_, const u32 index_) {
		// an index that was already out of range stays invalid
		return index_ < map_.size() ? map_[index_] : noIndex;
	}

	template <typename Parts_>
	Vector<bool> flagged(ref<const Parts_> parts_, ref<const DenseSet<PartKey>> rejected_) {
		auto drop = Vector<bool>(parts_.size(), false);
		for (auto i = 0uz; i < parts_.size(); ++i) {
			drop[i] = rejected_.contains(parts_[i].key);
		}
		return drop;
	}

	template <typename Parts_>
	void assignKeys(ref<Vector<Parts_>> parts_, ref<const Vector<PartKey>> keys_) {
		for (auto i = 0uz; i < parts_.size() && i < keys_.size(); ++i) {
			parts_[i].key = keys_[i];
		}
	}

	/** The single key source: every part gets its stored key before the first step runs. */
	void fillKeys(ref<NeutralScene> scene_) {
		auto meshNode = Vector<u32>(scene_.meshes.size(), noIndex);
		auto skinNode = Vector<u32>(scene_.skins.size(), noIndex);
		for (auto n = 0uz; n < scene_.nodes.size(); ++n) {
			const auto& node = scene_.nodes[n];
			if (node.mesh < meshNode.size() && meshNode[node.mesh] == noIndex) {
				meshNode[node.mesh] = static_cast<u32>(n);
			}
			if (node.skin < skinNode.size() && skinNode[node.skin] == noIndex) {
				skinNode[node.skin] = static_cast<u32>(n);
			}
		}
		// nodes last: their keys are read from names, the part keys above do not depend on stored node keys
		assignKeys(scene_.meshes, makePartKeys(PartKind::eMesh, scene_, meshNode));
		assignKeys(scene_.skins, makePartKeys(PartKind::eSkin, scene_, skinNode));
		assignKeys(scene_.images, makePartKeys(PartKind::eImage, scene_, {}));
		assignKeys(scene_.materials, makePartKeys(PartKind::eMaterial, scene_, {}));
		assignKeys(scene_.animations, makePartKeys(PartKind::eAnimation, scene_, {}));
		assignKeys(scene_.nodes, makePartKeys(PartKind::eNode, scene_, {}));
	}

	/**
	 * Removes rejected meshes, skins and images, then re-points every reference at the shifted indices;
	 * a reference to a removed part becomes `noIndex`.
	 */
	void removeRejected(ref<NeutralScene> scene_, ref<const DenseSet<PartKey>> rejected_) {
		if (rejected_.empty()) {
			return;
		}

		const auto dropMesh = flagged(scene_.meshes, rejected_);
		const auto dropSkin = flagged(scene_.skins, rejected_);
		const auto dropImage = flagged(scene_.images, rejected_);

		const auto meshMap = erasePartsIf(scene_.meshes, dropMesh);
		const auto skinMap = erasePartsIf(scene_.skins, dropSkin);
		const auto imageMap = erasePartsIf(scene_.images, dropImage);

		for (auto& node : scene_.nodes) {
			if (node.mesh != noIndex) {
				node.mesh = remapped(meshMap, node.mesh);
			}
			if (node.skin != noIndex) {
				node.skin = remapped(skinMap, node.skin);
			}
		}
		for (auto& material : scene_.materials) {
			for (auto& [name, slot] : material.textures) {
				if (slot.image != noIndex) {
					slot.image = remapped(imageMap, slot.image);
				}
			}
		}
	}
}
