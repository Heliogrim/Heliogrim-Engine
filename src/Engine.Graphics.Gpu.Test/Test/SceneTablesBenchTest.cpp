#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/MillionScene.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import Engine.Logging;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using namespace hg::test::gpu;

namespace {
	enum class Group : u8 {
		eStatic,
		eUneven,
		eDynamic,
		eAll
	};

	struct Row {
		Group group = Group::eAll;
		// 0 takes the smallest fitting class of the default set
		u32 blockClass = 0u;
		f32 growthFactor = 1.5F;
		bool smallMaximum = false;
		bool resize = false;
	};

	struct Cell {
		math::ivec3 cell {};
		Vector<math::fvec3> centres {};
		Opt<GroupId> group = None;
		u64 slots = 0uLL;
	};

	struct Counts {
		u64 live = 0uLL;
		u64 expectedLive = 0uLL;
		u64 allocated = 0uLL;
		u64 highWater = 0uLL;
		u64 growths = 0uLL;
		u64 capacity = 0uLL;
		u64 failed = 0uLL;
		u64 blocks = 0uLL;
		u64 allocatorBlocks = 0uLL;
	};

	constexpr auto sceneSeed = 1uLL;
	constexpr auto sequenceSeed = 2uLL;
	constexpr auto fillFrames = 64u;
	constexpr auto churnSteps = 32u;
	constexpr auto churnDynamic = 1000u;
	constexpr auto initialCapacity = 1u << 14;
	constexpr auto maximumCapacity = 1u << 21;
	constexpr auto smallMaximumCapacity = 1u << 20;
	constexpr auto unevenCells = 4096u;
	constexpr auto unevenPopulation = 500u;
	constexpr auto sizeSeed = 3uLL;
	constexpr auto resizedCellsPerStep = 256u;
	constexpr auto capacityStep = 256u;

	[[nodiscard]] Counts countBlocks(ref<const MillionScene> scene_, ref<const Row> row_);

	void populate(ref<Cell> cell_, ref<std::mt19937_64> random_);
}

namespace hg::test {
	TEST(MillionScene, IsDeterministic) {
		const auto first = makeMillionScene(sceneSeed);
		const auto second = makeMillionScene(sceneSeed);
		const auto other = makeMillionScene(sceneSeed + 1uLL);

		EXPECT_TRUE(first == second);
		EXPECT_FALSE(first.geometries == other.geometries);
		EXPECT_FALSE(first.instances == other.instances);

		ASSERT_EQ(first.geometries.size(), 1'000uz);
		for (const auto& geometry : first.geometries) {
			EXPECT_GE(geometry.triangles, 500u);
			EXPECT_LE(geometry.triangles, 5'000u);
			EXPECT_GT(geometry.sections[0], 0u);
			EXPECT_GT(geometry.sections[1], 0u);
			EXPECT_EQ(geometry.sections[0] + geometry.sections[1], geometry.triangles);
		}

		ASSERT_EQ(first.instances.size(), 1'000'000uz);
		auto cells = std::array<u32, 64> {};
		auto dynamic = 0u;
		auto misplaced = 0u;
		const auto& instances = first.instances;
		EXPECT_EQ(first.geometries[0].triangles, 2532u);
		EXPECT_EQ(first.geometries[1].triangles, 3353u);
		EXPECT_EQ(first.geometries[999].triangles, 3214u);
		EXPECT_EQ(instances[0].world[3].x, 241620.F / 1024.F);
		EXPECT_EQ(instances[0].world[3].z, 27554.F / 1024.F);
		EXPECT_EQ(instances[900'000].world[3].x, 976867.F / 1024.F);
		EXPECT_EQ(instances[900'000].world[3].z, 736870.F / 1024.F);
		for (const auto& instance : first.instances) {
			EXPECT_LT(instance.geometry, 1'000u);
			const auto position = math::fvec3 { instance.world[3] };
			const auto low = math::fvec3 { instance.cell } * 256.F;
			misplaced += instance.cell.x < 0 || instance.cell.x > 7 || instance.cell.z < 0 || instance.cell.z > 7 ||
				instance.cell.y != 0 || position.x < low.x || position.x >= low.x + 256.F || position.z < low.z ||
				position.z >= low.z + 256.F;
			if (not instance.isStatic) {
				++dynamic;
				continue;
			}

			++cells[static_cast<std::size_t>(instance.cell.z * 8 + instance.cell.x) % 64uz];
		}
		EXPECT_EQ(misplaced, 0u);
		EXPECT_EQ(dynamic, 100'000u);
		EXPECT_EQ(std::ranges::count(cells, 14'063u), 32);
		EXPECT_EQ(std::ranges::count(cells, 14'062u), 32);
	}

	TEST_F(MillionSceneRunner, Fills10K) {
		ASSERT_NO_FATAL_FAILURE(fill(10'000u, 64u));
		expectScene();
	}

	// Dev-only: measures the host fill, takeUploads and uploaded bytes of the 1M scene; run RelWithDebInfo.
	TEST_F(MillionSceneRunner, DISABLED_Fills1M) {
		ASSERT_NO_FATAL_FAILURE(fill(1'000'000u, 1'000u));
		expectScene();

		std::cout
			<< std::format("host fill: {:.1f} ms (allocation and writeInstance of every instance)\n", fillMillis)
			<< std::format("takeUploads: {:.1f} ms (the one call after the fill)\n", takeMillis)
			<< std::format("uploaded: {} bytes (staged run bytes of all tables; no growth copies or fills)\n", uploadedBytes);
	}

	// Dev-only; run RelWithDebInfo.
	TEST(SceneTablesBench, DISABLED_BlockClassCounts) {
		Logger::setup();

		const auto scene = makeMillionScene(sceneSeed);
		constexpr auto rows = std::array {
			Row { .group = Group::eStatic, .blockClass = 32u },
			Row { .group = Group::eStatic, .blockClass = 64u },
			Row { .group = Group::eStatic, .blockClass = 128u },
			Row { .group = Group::eStatic, .blockClass = 256u },
			Row { .group = Group::eStatic },
			Row { .group = Group::eDynamic, .blockClass = 256u },
			Row { .growthFactor = 1.25F },
			Row { .growthFactor = 1.5F },
			Row { .growthFactor = 2.F },
			Row { .group = Group::eUneven, .blockClass = 32u },
			Row { .group = Group::eUneven, .blockClass = 64u },
			Row { .group = Group::eUneven, .blockClass = 128u },
			Row { .group = Group::eUneven, .blockClass = 256u },
			Row { .group = Group::eUneven },
			Row { .smallMaximum = true },
			Row { .group = Group::eUneven, .blockClass = 32u, .resize = true },
			Row { .group = Group::eUneven, .blockClass = 64u, .resize = true },
			Row { .group = Group::eUneven, .blockClass = 128u, .resize = true },
			Row { .group = Group::eUneven, .blockClass = 256u, .resize = true },
			Row { .group = Group::eUneven, .resize = true }
		};

		std::cout
			<< std::format(
				"Sequence: {} fill frames (per frame 1/{} of the static cells and of the dynamic instances), then {} frames that each\n"
				"despawn and respawn one random static cell and {} random dynamic instances. Capacity starts at {}, is rounded\n"
				"to {} and is capped, like the allocator's maxInstances, at {} (the default maximum; the \"maximum {}\" row takes that instead).\n"
				"Scene seed {}, sequence seed {}.\n",
				fillFrames, fillFrames, churnSteps, churnDynamic, initialCapacity, capacityStep, maximumCapacity,
				smallMaximumCapacity, sceneSeed, sequenceSeed
			)
			<< std::format(
				"static cells: the scene's cells of 14,063 or 14,062 instances; both round to 14,080 slots in every class, so these\n"
				"rows are equal. static cells, uneven: {} cells of 1 to {} instances drawn from the scene seed.\n"
				"static cells, resized: the uneven cells, but each churn frame respawns {} random cells, each with a new size drawn\n"
				"from size seed {}. High-water mark minus allocated slots is what free and not yet retired blocks strand.\n\n",
				unevenCells, unevenPopulation, resizedCellsPerStep, sizeSeed
			)
			<< "Configuration: instance group and class policy.\n"
			<< "GPU: n/a, host only.\n"
			<< "Block class: instances per block.\n"
			<< "Growth factor: capacity multiplier.\n"
			<< "Live instances: count after the sequence.\n"
			<< "Allocated slots: blocks times class, over the live static groups and the dynamic pool;\n"
			"blocks freed but not yet retired excluded. The bench's own sum of its blocks' classes;\n"
			"its block count is checked against the allocator's blockCount.\n"
			<< "Blocks: live blocks, the allocator's blockCount.\n"
			<< "High-water mark: highest slot index ever used plus one, in slots.\n"
			<< "Growths: number of growths.\n"
			<< "Capacity: slots at the end.\n"
			<< "Failed allocations: instances the allocator refused.\n\n"
			<< "| Configuration | GPU | Block class | Growth factor | Live instances | Allocated slots "
			"| Blocks | High-water mark | Growths | Capacity | Failed allocations |\n"
			<< "|---|---|---|---|---|---|---|---|---|---|---|\n";

		for (const auto& row : rows) {
			const auto counts = countBlocks(scene, row);
			EXPECT_EQ(counts.live, counts.expectedLive);
			EXPECT_EQ(counts.blocks, counts.allocatorBlocks);
			if (not row.smallMaximum) {
				EXPECT_EQ(counts.failed, 0uLL);
			}
			const auto group = row.smallMaximum ? std::format("all, maximum {}", smallMaximumCapacity) :
				row.resize ? "static cells, resized" :
				row.group == Group::eStatic ? "static cells" :
				row.group == Group::eUneven ? "static cells, uneven" :
				row.group == Group::eDynamic ? "dynamic pool" : "all";
			std::cout << std::format(
				"| {}, {} | n/a | {} | {} | {} | {} | {} | {} | {} | {} | {} |\n",
				group,
				row.blockClass == 0u || row.group == Group::eDynamic ? "default classes" : "one class",
				row.blockClass == 0u ? String { "smallest fit" } : std::format("{}", row.blockClass),
				row.growthFactor,
				counts.live,
				counts.allocated,
				counts.allocatorBlocks,
				counts.highWater,
				counts.growths,
				counts.capacity,
				counts.failed
			);
		}

		Logger::destroy();
	}
}

/**/

namespace {
	Counts countBlocks(ref<const MillionScene> scene_, ref<const Row> row_) {
		const auto maximum = row_.smallMaximum ? smallMaximumCapacity : maximumCapacity;
		auto desc = BlockAllocatorDesc { .maxInstances = maximum };
		if (row_.blockClass != 0u && row_.group != Group::eDynamic) {
			desc.blockClasses = { row_.blockClass };
		}
		const auto largest = desc.blockClasses.back();

		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, desc };
		auto result = Counts {};

		auto cells = Vector<Cell> {};
		auto spawns = 0uz;
		for (const auto& instance : scene_.instances) {
			if (row_.group == Group::eUneven) {
				break;
			}

			if (instance.isStatic && row_.group != Group::eDynamic) {
				if (cells.empty() || cells.back().cell != instance.cell) {
					cells.push_back({ .cell = instance.cell });
				}
				cells.back().centres.emplace_back(instance.world[3]);

			} else if (not instance.isStatic && row_.group != Group::eStatic) {
				++spawns;
			}
		}

		if (row_.group == Group::eUneven) {
			auto populations = std::mt19937_64 { sceneSeed };
			for (auto i = 0u; i < unevenCells; ++i) {
				auto& cell = cells.emplace_back();
				cell.cell = math::ivec3 { static_cast<s32>(i % 64u), 0, static_cast<s32>(i / 64u) };
				populate(cell, populations);
			}
		}

		// a refused instance keeps its entry, so that every row of a group draws the same picks
		auto dynamic = Vector<Opt<InstanceId>> {};
		auto dynamicBlocks = std::set<u32> {};
		auto capacity = u64 { initialCapacity };

		const auto spawnCell = [&](ref<Cell> cell_) {
			auto ids = Vector<InstanceId>(cell_.centres.size());
			cell_.group = allocator.allocateGroup(cell_.cell, true, cell_.centres, ids);
			cell_.slots = 0uLL;
			if (not cell_.group.has_value()) {
				result.failed += ids.size();
				return;
			}

			result.expectedLive += ids.size();
			// the split of allocateGroup: chunks of the largest class, each in the smallest class that fits
			for (auto rest = ids.size(); rest > 0uz;) {
				const auto chunk = std::min<std::size_t>(rest, largest);
				cell_.slots += *std::ranges::lower_bound(desc.blockClasses, static_cast<u32>(chunk));
				rest -= chunk;
			}
		};

		const auto spawnDynamic = [&](const std::size_t count_) {
			for (auto i = 0uz; i < count_; ++i) {
				const auto id = allocator.allocateDynamic();
				if (not id.has_value()) {
					++result.failed;
					dynamic.emplace_back(None);
					continue;
				}

				++result.expectedLive;
				dynamic.emplace_back(*id);
				dynamicBlocks.insert(allocator.blockOf(*id)->first);
			}
		};

		const auto endFrame = [&] {
			queue->extract([] { return 1uLL; }, 1uLL);
			const auto required = std::max<u64>(allocator.stats().instanceHighWater, initialCapacity);
			const auto next = grownCapacity(capacity, required, row_.growthFactor, capacityStep, maximum);
			result.growths += next != capacity;
			capacity = next;
		};

		for (auto frame = 0uz; frame < fillFrames; ++frame) {
			for (auto i = cells.size() * frame / fillFrames; i < cells.size() * (frame + 1uz) / fillFrames; ++i) {
				spawnCell(cells[i]);
			}
			spawnDynamic(spawns * (frame + 1uz) / fillFrames - spawns * frame / fillFrames);
			endFrame();
		}

		auto random = std::mt19937_64 { sequenceSeed };
		auto sizes = std::mt19937_64 { sizeSeed };
		const auto respawns = row_.resize ? resizedCellsPerStep : 1u;
		for (auto step = 0u; step < churnSteps; ++step) {
			for (auto i = 0u; i < respawns && not cells.empty(); ++i) {
				auto& cell = cells[random() % cells.size()];
				if (cell.group.has_value()) {
					allocator.freeGroup(*cell.group);
					result.expectedLive -= cell.centres.size();
				}
				if (row_.resize) {
					populate(cell, sizes);
				}
				spawnCell(cell);
			}
			if (spawns > 0uz) {
				for (auto i = 0u; i < churnDynamic && not dynamic.empty(); ++i) {
					auto& id = dynamic[random() % dynamic.size()];
					if (id.has_value()) {
						allocator.free(*id);
						--result.expectedLive;
					}
					id = dynamic.back();
					dynamic.pop_back();
				}
				spawnDynamic(churnDynamic);
			}
			endFrame();
		}

		result.live = allocator.stats().instanceCount;
		result.highWater = allocator.stats().instanceHighWater;
		result.capacity = capacity;
		result.allocatorBlocks = allocator.stats().blockCount;
		result.blocks = dynamicBlocks.size();
		result.allocated = dynamicBlocks.size() * u64 { largest };
		for (const auto& cell : cells) {
			if (cell.group.has_value()) {
				result.allocated += cell.slots;
				result.blocks += (cell.centres.size() + largest - 1uz) / largest;
			}
		}
		return result;
	}

	void populate(ref<Cell> cell_, ref<std::mt19937_64> random_) {
		const auto count = 1u + static_cast<u32>(random_() % unevenPopulation);
		cell_.centres.clear();
		for (auto k = 0u; k < count; ++k) {
			cell_.centres.emplace_back(static_cast<f32>(k), 0.F, 0.F);
		}
	}
}
