#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Cell;
import Engine.Cell.Package;
import Engine.Common;
import Engine.Level;
import Engine.Resource.Archive;
import Engine.Resource.Package;
import std;
#endif

namespace hg::test {

	struct DensityMix {
		u32 sparseActors = 3u;
		u32 denseActors = 600u;
		f32 denseShare = 0.1f;
	};

	struct SyntheticCellSetDesc {
		s32 leavesX = 13;
		s32 leavesZ = 13;
		f64 leafSize = 256.0;
		f32 caveShare = 0.25f;
		u32 seed = 42u;
		DensityMix density;
	};

	/* Packages on disk, opened through the real storage system. */
	class PackageStore {
	public:
		explicit PackageStore(std::filesystem::path scratch_);

		~PackageStore();

	private:
		struct Impl;

	private:
		uptr<Impl> _impl;

	public:
		/* False when the commit was refused. */
		[[nodiscard]] bool mutate(ref<const std::filesystem::path> file_, ref<const std::function<bool(ref<engine::resource::ReadWritePackage>)>> fn_);

		/* False when the archive could not be queried. */
		[[nodiscard]] bool read(
			ref<const std::filesystem::path> file_,
			ref<const engine::resource::ArchiveGuid> guid_,
			ref<const std::function<void(ref<engine::resource::Archive>)>> fn_
		);
	};

	/* Removes its directory on destruction. */
	struct TempCellSet {
		std::filesystem::path root;
		engine::cell::CellManifest manifest;
		Vector<engine::cell::ManifestRow> rows;

		TempCellSet() = default;

		TempCellSet(mref<TempCellSet> other_) noexcept;

		TempCellSet(ref<const TempCellSet>) = delete;

		~TempCellSet();
	};

	[[nodiscard]] std::filesystem::path makeTempDir(std::string_view name_);

	[[nodiscard]] inline std::filesystem::path manifestPath(ref<const TempCellSet> cells_) {
		return cells_.root / "cells.hgpkg";
	}

	/* The one level guid the cell tests give their manifest rows. */
	inline const LevelGuid testLevel = LevelGuid { 1u, u16 { 2u }, u16 { 2u }, 3uLL };

	[[nodiscard]] inline engine::cell::CellKey keyOf(
		const s32 x_,
		const s32 z_,
		const engine::cell::LayerId layer_ = engine::cell::surfaceLayer
	) {
		return engine::cell::CellKey { engine::cell::CellCoord { x_, z_ }, layer_ };
	}

	[[nodiscard]] inline engine::cell::CellKey keyOf(const s32 x_, const s32 z_, const u8 layer_) {
		return keyOf(x_, z_, engine::cell::LayerId { layer_ });
	}

	[[nodiscard]] inline engine::cell::ManifestRow rowOf(
		const engine::cell::CellKey key_,
		const LevelGuid level_ = testLevel,
		const f32 yMin_ = 0.F,
		const f32 yMax_ = 1.F
	) {
		return engine::cell::ManifestRow {
			.key = key_,
			.level = level_,
			.locator = "cell",
			.packageBytes = 10uLL,
			.actorCount = 1u,
			.yMin = yMin_,
			.yMax = yMax_
		};
	}

	/* One group per entry of `actors_`, with the render instance count taken from `render_`. */
	[[nodiscard]] inline engine::cell::CellHeader sampleHeader(
		const engine::cell::CellManifestGuid guid_,
		const engine::cell::CellKey key_,
		const std::span<const u32> actors_,
		const std::span<const u32> render_
	) {
		using namespace engine::cell;
		auto header = CellHeader {};
		header.key = key_;
		for (auto idx = 0u; idx < actors_.size(); ++idx) {
			header.hierarchy.push_back(GroupNode { .bounds = {}, .left = ~0u, .right = ~0u, .group = idx });
			header.groups.push_back(
				GroupInfo {
					.id = idx,
					.actorCount = actors_[idx],
					.renderInstanceCount = render_[idx],
					.bytes = 100u * actors_[idx],
					.archive = groupArchiveGuid(guid_, key_, idx)
				}
			);
			header.renderInstanceCount += render_[idx];
		}
		return header;
	}

	[[nodiscard]] TempCellSet makeSyntheticCellSet(ref<const SyntheticCellSetDesc> desc_);
}
