#include "pch.h"

/**/

#include <Engine.Cell.Test/CellFixtures.hpp>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#else
#include <unistd.h>
#endif

#include <Engine.Common/__macro.hpp>

import Engine.Cell;
import Engine.Cell.Package;
import Engine.Common;
import Engine.Config;
import Engine.Diagnostics;
import Engine.Level;
import Engine.Resource.Archive;
import Engine.Resource.Package;
import Engine.Storage.Action;
import Engine.Storage.Boot;
import Engine.Storage.Package;
import Engine.Storage.Registry;
import Engine.Storage.System;

using namespace hg::engine::storage::system;
using namespace hg::engine::storage;
using namespace hg::engine::resource;
using namespace hg::engine::cell;
using namespace hg::engine;
using namespace hg;

namespace stdfs = std::filesystem;

namespace {
	[[nodiscard]] u32 processId() noexcept;
}

struct test::PackageStore::Impl {
	StorageRegistry registry {};
	StorageActionResolver resolver {};
	StorageSystem system { registry, resolver };
	ptr<LocalFileSystemProvider> lfs = nullptr;

	[[nodiscard]] Arci<PackageStorage> packageAt(ref<const stdfs::path> path_) {
		auto guid = Guid {};
		GuidGenerate(guid);
		auto file = registry.insert(FileStorageDescriptor { FileUrl { "file+cache"sv, hg::fs::Path { path_ } } });
		return registry.insert(PackageStorageDescriptor { PackageUrl { clone(guid) }, ::hg::move(file) }).into<PackageStorage>();
	}
};

test::PackageStore::PackageStore(stdfs::path scratch_) :
	_impl(make_uptr<Impl>()) {
	Config cfg {};
	_impl->registry.setup(cfg);
	initActionResolver(_impl->system, _impl->resolver);

	auto lfsOwned = make_uptr<LocalFileSystemProvider>();
	_impl->lfs = lfsOwned.get();
	_impl->registry.addProvider(::hg::move(lfsOwned));
	_impl->registry.addRepository(_impl->lfs->makeCacheRepository(hg::fs::Path { scratch_ }));
}

test::PackageStore::~PackageStore() = default;

bool test::PackageStore::mutate(ref<const stdfs::path> file_, ref<const std::function<bool(ref<ReadWritePackage>)>> fn_) {
	const auto pack = _impl->packageAt(file_);
	return _impl->system.mutate(clone(pack), [&](_Inout_ ref<ReadWritePackage> rwp_) -> bool { return fn_(rwp_); }).has_value();
}

bool test::PackageStore::read(ref<const stdfs::path> file_, ref<const ArchiveGuid> guid_, ref<const std::function<void(ref<Archive>)>> fn_) {
	const auto pack = _impl->packageAt(file_);
	auto arch = _impl->registry.insert(ArchiveStorageDescriptor { ArchiveUrl { guid_ }, clone(pack).into<IStorage>() }).into<ArchiveStorage>();
	return _impl->system.query(::hg::move(arch), [&](_In_ ref<StorageReadonlyArchive> arch_) { fn_(arch_); }).has_value();
}

/**/

test::TempCellSet::TempCellSet(mref<TempCellSet> other_) noexcept :
	root(::hg::move(other_.root)),
	manifest(::hg::move(other_.manifest)),
	rows(::hg::move(other_.rows)) {
	other_.root.clear();
}

test::TempCellSet::~TempCellSet() {
	if (not root.empty()) {
		std::error_code ec {};
		stdfs::remove_all(root, ec);
	}
}

stdfs::path test::makeTempDir(const std::string_view name_) {
	static auto counter = std::atomic_uint {};
	auto dir = stdfs::temp_directory_path() / "heliogrim-test" / "cell" / std::format("{}-{}-{}", name_, processId(), counter.fetch_add(1u));
	stdfs::create_directories(dir);
	return dir;
}

test::TempCellSet test::makeSyntheticCellSet(ref<const SyntheticCellSetDesc> desc_) {
	auto cells = TempCellSet {};
	cells.root = makeTempDir("synthetic");
	/* Derived from the seed, so the same desc writes the same guids. */
	cells.manifest = CellManifest { desc_.leafSize, CellManifestGuid { Guid { desc_.seed, 0x57u, 0x4cu, 0x44uLL } } };

	/* The cave layer sits below the surface band. */
	std::ignore = cells.manifest.addLayer(LayerDesc { LayerId { 1u }, "cave", -512.F, -16.F });

	auto leaves = Vector<CellCoord> {};
	for (auto z = 0; z < desc_.leavesZ; ++z) {
		for (auto x = 0; x < desc_.leavesX; ++x) {
			leaves.push_back(CellCoord { x, z });
		}
	}

	auto rng = std::mt19937 { desc_.seed };
	auto shuffled = leaves;
	std::ranges::shuffle(shuffled, rng);
	const auto caveCount = static_cast<std::size_t>(std::floor(static_cast<f64>(leaves.size()) * static_cast<f64>(desc_.caveShare)));
	shuffled.resize(caveCount);

	auto keys = Vector<CellKey> {};
	for (const auto& coord : leaves) {
		keys.push_back(CellKey { coord, surfaceLayer });
	}
	for (const auto& coord : shuffled) {
		keys.push_back(CellKey { coord, LayerId { 1u } });
	}

	auto store = PackageStore { cells.root };
	auto dense = std::uniform_real_distribution<f32> { 0.F, 1.F };
	for (const auto& key : keys) {
		auto row = ManifestRow {};
		row.key = key;
		auto guid = Guid {};
		GuidGenerate(guid);
		row.level = LevelGuid { guid };
		row.locator = std::format("cells/{}_{}_{}.hgpkg", key.coord.x, key.coord.z, static_cast<u32>(key.layer));
		row.actorCount = dense(rng) < desc_.density.denseShare ? desc_.density.denseActors : desc_.density.sparseActors;

		const auto path = cells.root / row.locator;
		stdfs::create_directories(path.parent_path());

		auto header = CellHeader {};
		header.key = key;
		auto keep = Vector<uptr<BufferArchive>> {};
		const auto written = store.mutate(path, [&](ReadWritePackage& rwp_) {
			return writeCell(rwp_, cells.manifest.guid(), header, {}, {}, keep, ArchiveType::eSerializedStructure).has_value();
		});
		if (not written) {
			ADD_FAILURE() << "synthetic cell write refused: " << path.string();
			return cells;
		}

		row.packageBytes = static_cast<u64>(stdfs::file_size(path));
		cells.manifest.upsert(::hg::move(row));
	}

	for (const auto& entry : cells.manifest.rows()) {
		cells.rows.push_back(entry.second);
	}

	auto keep = Vector<uptr<BufferArchive>> {};
	const auto written = store.mutate(manifestPath(cells), [&](ReadWritePackage& rwp_) {
		return writeManifest(rwp_, cells.manifest, keep, ArchiveType::eSerializedStructure).has_value();
	});
	if (not written) {
		ADD_FAILURE() << "synthetic manifest write refused";
	}
	return cells;
}

/**/

namespace {
	[[nodiscard]] u32 processId() noexcept {
		#if defined(_WIN32)
		return static_cast<u32>(::GetCurrentProcessId());
		#else
		return static_cast<u32>(::getpid());
		#endif
	}
}
