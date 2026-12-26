#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/MillionScene.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import Engine.Logging;
import std;

using namespace hg::engine::graphics::scene;
using namespace hg::engine::graphics;
using namespace hg::test::gpu;
using namespace hg;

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

#if defined(NDEBUG)
	constexpr auto debugBuild = false;
#else
	constexpr auto debugBuild = true;
#endif
	constexpr auto debugRefusal = "not measured: Debug build, build RelWithDebInfo to run the upload runners";

	// GPU load of the upload runners.
	constexpr auto repeats = 7uz;
	constexpr auto warmupFrames = 50u;
	constexpr auto timedFrames = 200u;
	constexpr auto runnerInstances = 1'000'000u;
	constexpr auto moveCounts = std::array { 1'000u, 10'000u, 100'000u };
	constexpr auto refsChanges = 10'000u;
	constexpr auto hydrateInstances = 10'000u;
	// records; the bytes of both run lengths lie between the thresholds
	constexpr auto hydrateRuns = std::array { 32u, 128u };
	// the reference first
	constexpr auto scatterRunOptions = std::array { 4096uLL, 1024uLL, 16384uLL };
	constexpr auto growthInstances = 1u << 20u;
	constexpr auto growthAdded = 1u << 12u;
	constexpr auto groupSize = 1u << 14u;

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

	struct Point {
		String configuration;
		String option;
		std::array<f64, repeats> medians {};
		std::array<f64, repeats> p95s {};
		std::array<f64, repeats> takes {};
		/** One sample per repeat has no p95. */
		bool singleFrame = false;
		bool exact = true;
		u64 bytes = 0uLL;
		// of the last frame
		f64 takeMillis = 0.0;
	};

	/** Instances in tables of their own, with the host value of every transform. */
	class UploadState final {
	public:
		UploadState(ref<const sptr<Device>> device_, GpuSceneBudget budget_);

		UploadState(ref<const UploadState>) = delete;

		UploadState(mref<UploadState>) = delete;

		/** Every submission of these tables must have finished. */
		~UploadState();

	public:
		ref<UploadState> operator=(ref<const UploadState>) = delete;

		ref<UploadState> operator=(mref<UploadState>) = delete;

	public:
		Arc<RetireQueue> queue;
		uptr<GpuSceneTables> tables;
		Vector<InstanceId> ids;
		Vector<f32> heights;
		Vector<u32> materials;

	public:
		[[nodiscard]] bool add(const u32 count_);

		[[nodiscard]] bool addDynamic(const u32 count_);

		void write(const size_t at_, const bool teleported_);

		/** The translation of every instance, and every record of the `changed_` ones as the take `serial_` wrote it. */
		[[nodiscard]] bool exact(ref<const Words> words_, std::span<const size_t> changed_, const u32 serial_) const;
	};

	/** Whole records of one slot: transform, previous, stamp and refs. */
	[[nodiscard]] bool sameRecords(
		ref<const Words> words_,
		const u32 slot_,
		ref<const math::fmat4> world_,
		ref<const math::fmat4> previous_,
		const u32 stamp_,
		ref<const InstanceRefs> refs_
	);

	/** Upload bytes of the tables and of the scatter entries. */
	[[nodiscard]] u64 bytesOf(ref<const SceneUploads> uploads_);

	[[nodiscard]] f64 millisSince(const std::chrono::steady_clock::time_point start_);

	/** `percent_` 50 is the median. */
	[[nodiscard]] f64 percentileOf(Vector<f64> samples_, const u32 percent_);

	/** Prints the schema table; `options_` consecutive points share a configuration, the first is the reference. */
	void report(ref<const sptr<Device>> device_, const StringView title_, const std::span<const Point> points_, const size_t options_);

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

	/**/

	class SceneUploadRunner :
		public MillionSceneRunner {
	protected:
		/** One frame with a timed pass; accepts the uploads. None if it failed. */
		[[nodiscard]] Opt<f64> timedFrame(
			ref<GpuSceneTables> tables_,
			const nmpt<gpu::ScatterPipeline> scatter_,
			ref<engine::graphics::TimestampPool> timestamps_,
			const StringView pass_,
			ref<Point> point_
		) {
			const auto start = std::chrono::steady_clock::now();
			auto uploads = tables_.takeUploads();
			point_.takeMillis = millisSince(start);
			point_.bytes = bytesOf(uploads);

			const auto submission = submit(
				{ .scene = uploads, .geometry = {} },
				{ .readback = false, .scatter = scatter_, .timestamps = &timestamps_, .timedPass = pass_ }
			);
			std::ignore = submission->read();
			auto millis = submission->millis();
			if (HasFailure()) {
				millis = None;
			}

			if (millis.has_value()) {
				tables_.accept(std::move(uploads));
			}
			return millis;
		}

		/** 7 repeats of warm-up and timed frames over the filled scene, `write_` before each take. */
		[[nodiscard]] bool frames(
			ref<const std::function<void()>> write_,
			const nmpt<gpu::ScatterPipeline> scatter_,
			ref<engine::graphics::TimestampPool> timestamps_,
			const StringView pass_,
			ref<Point> point_
		) {
			for (auto repeat = 0uz; repeat < repeats; ++repeat) {
				auto samples = Vector<f64> {};
				auto takes = Vector<f64> {};
				for (auto frame = 0u; frame < warmupFrames + timedFrames; ++frame) {
					write_();
					const auto millis = timedFrame(*_tables, scatter_, timestamps_, pass_, point_);
					if (not millis.has_value()) {
						ADD_FAILURE() << "no timing in repeat " << repeat << " frame " << frame;
						return false;
					}

					if (frame >= warmupFrames) {
						samples.push_back(*millis);
						takes.push_back(point_.takeMillis);
					}
				}
				point_.medians[repeat] = percentileOf(samples, 50u);
				point_.p95s[repeat] = percentileOf(samples, 95u);
				point_.takes[repeat] = percentileOf(takes, 50u);
			}
			return true;
		}

		/** One more frame that reads the tables back into `_words`. */
		void readbackFrame(const nmpt<gpu::ScatterPipeline> scatter_) {
			auto uploads = _tables->takeUploads();
			_words = submit({ .scene = uploads, .geometry = {} }, { .scatter = scatter_ })->read();
			_tables->accept(std::move(uploads));
		}

		/** The refs `fill` gave an instance of `geometry_`, with `materialBase_`. */
		[[nodiscard]] InstanceRefs refsOf(const u32 geometry_, const u32 materialBase_) const {
			return {
				.geometry = _meshes[geometry_].geometry,
				.materialBase = materialBase_,
				.flags = static_cast<u32>(InstanceFlag::eVisible) | static_cast<u32>(InstanceFlag::eCastShadow) |
					static_cast<u32>(InstanceFlag::eUniformScale)
			};
		}

		/** Every instance once, in a fixed random order. */
		[[nodiscard]] Vector<u32> shuffled() const {
			auto order = Vector<u32>(_scene.instances.size());
			std::iota(order.begin(), order.end(), 0u);
			auto random = std::mt19937_64 { sequenceSeed };
			std::ranges::shuffle(order, random);
			return order;
		}
	};

	TEST_F(SceneUploadRunner, DISABLED_ScatterMoves1M) {
		if (debugBuild) {
			GTEST_SKIP() << debugRefusal;
		}

		ASSERT_NO_FATAL_FAILURE(fill(runnerInstances, 1'000u));
		ASSERT_FALSE(HasFailure());
		auto scatter = gpu::ScatterPipeline {};
		auto timestamps = engine::graphics::TimestampPool { device(), 2u };
		const auto order = shuffled();
		auto next = 0uz;
		auto step = 0u;
		auto points = Vector<Point> {};

		for (const auto moves : moveCounts) {
			const auto write = [&] {
				++step;
				for (auto k = 0u; k < moves; ++k) {
					const auto at = order[next++ % order.size()];
					auto& instance = _scene.instances[at];
					instance.world[3].y = static_cast<f32>(step % 4096u) / 128.F;
					writeInstance(
						*_tables,
						_ids[at],
						{ .world = instance.world, .geometry = _meshes[instance.geometry].geometry }
					);
				}
			};

			auto point = Point { .configuration = std::format("1M, {} moves", moves), .option = "-" };
			ASSERT_TRUE(frames(write, &scatter, timestamps, "scene::scatter", point));
			// the instances the next write picks, with what they held before it
			auto changed = Vector<std::pair<u32, math::fmat4>> {};
			for (auto k = 0u; k < moves; ++k) {
				const auto at = order[(next + k) % order.size()];
				changed.emplace_back(at, _scene.instances[at].world);
			}
			write();
			readbackFrame(&scatter);
			ASSERT_FALSE(HasFailure());
			for (const auto& [at, previous] : changed) {
				const auto& instance = _scene.instances[at];
				const auto refs = refsOf(instance.geometry, 0u);
				point.exact = point.exact &&
					sameRecords(_words, _ids[at].index, instance.world, previous, _tables->lastDrawnSerial(), refs);
			}
			points.push_back(std::move(point));
		}

		report(device(), "scene::scatter, ms per frame", points, 1uz);
		expectScene();
	}

	TEST_F(SceneUploadRunner, DISABLED_RefsChanges1M) {
		if (debugBuild) {
			GTEST_SKIP() << debugRefusal;
		}

		ASSERT_NO_FATAL_FAILURE(fill(runnerInstances, 1'000u));
		ASSERT_FALSE(HasFailure());
		auto scatter = gpu::ScatterPipeline {};
		auto timestamps = engine::graphics::TimestampPool { device(), 2u };
		const auto order = shuffled();
		auto materials = Vector<u32>(_scene.instances.size());
		auto next = 0uz;
		auto step = 0u;
		// nothing moves after the fill, so every stamp stays the one of the fill
		const auto filled = _tables->lastDrawnSerial();
		const auto write = [&] {
			++step;
			for (auto k = 0u; k < refsChanges; ++k) {
				const auto at = order[next++ % order.size()];
				const auto& instance = _scene.instances[at];
				materials[at] = step;
				writeInstance(
					*_tables,
					_ids[at],
					{ .world = instance.world, .geometry = _meshes[instance.geometry].geometry, .materialBase = step }
				);
			}
		};

		auto point = Point { .configuration = std::format("1M, {} refs changes", refsChanges), .option = "-" };
		ASSERT_TRUE(frames(write, &scatter, timestamps, {}, point));
		const auto first = next;
		write();
		readbackFrame(&scatter);
		ASSERT_FALSE(HasFailure());

		for (auto k = 0u; k < refsChanges; ++k) {
			const auto at = order[(first + k) % order.size()];
			const auto& instance = _scene.instances[at];
			const auto held = refsOf(instance.geometry, materials[at]);
			point.exact = point.exact &&
				sameRecords(_words, _ids[at].index, instance.world, instance.world, filled, held);
		}

		const auto& refs = _words[static_cast<u32>(SceneTable::eInstanceRefs)];
		auto wrong = 0uz;
		for (auto at = 0uz; at < _ids.size(); ++at) {
			wrong += recordAt<InstanceRefs>(refs, _ids[at].index).materialBase != materials[at];
		}
		point.exact = point.exact && wrong == 0uz;

		report(device(), "all upload passes, ms per frame", { &point, 1uz }, 1uz);
	}

	TEST_F(SceneUploadRunner, DISABLED_Hydrate10K) {
		if (debugBuild) {
			GTEST_SKIP() << debugRefusal;
		}

		auto scatter = gpu::ScatterPipeline {};
		auto timestamps = engine::graphics::TimestampPool { device(), 2u };
		auto points = Vector<Point> {};
		// every other run of `run` slots is freed and spawned again with new refs, so that the runs do not merge
		const auto sample = [&](const u32 run_, const u64 runBytes_, ref<Point> point_, ref<Opt<f64>> millis_) {
			auto state = UploadState { device(), { .scatterRunBytes = runBytes_ } };
			ASSERT_TRUE(state.addDynamic(3u * hydrateInstances));
			const auto untimed = [&] {
				auto uploads = state.tables->takeUploads();
				std::ignore = submit({ .scene = uploads, .geometry = {} }, { .readback = false })->read();
				ASSERT_FALSE(HasFailure());
				state.tables->accept(std::move(uploads));
			};
			ASSERT_NO_FATAL_FAILURE(untimed());

			auto spawned = Vector<size_t> {};
			for (auto at = 0uz; at < state.ids.size() && spawned.size() < hydrateInstances; ++at) {
				if ((state.ids[at].index / run_) % 2u == 0u) {
					spawned.push_back(at);
				}
			}
			ASSERT_EQ(spawned.size(), hydrateInstances);

			for (const auto at : spawned) {
				state.tables->free(state.ids[at]);
			}
			// the last frame has finished, so the retired slots are free for the spawns
			state.queue->drain();
			ASSERT_NO_FATAL_FAILURE(untimed());
			for (const auto at : spawned) {
				const auto id = state.tables->allocateDynamic();
				ASSERT_TRUE(id.has_value());
				state.ids[at] = *id;
				state.materials[at] = 1u;
				state.write(at, false);
			}

			millis_ = timedFrame(*state.tables, &scatter, timestamps, {}, point_);
			ASSERT_TRUE(millis_.has_value());
			const auto serial = state.tables->lastDrawnSerial();
			point_.exact = point_.exact && state.exact(frame(*state.tables), spawned, serial);
			ASSERT_FALSE(HasFailure());
		};

		for (const auto run : hydrateRuns) {
			const auto first = points.size();
			for (const auto bytes : scatterRunOptions) {
				points.push_back(
					{
						.configuration = std::format("{} spawns in runs of {}", hydrateInstances, run),
						.option = std::format("scatterRunBytes {}", bytes),
						.singleFrame = true
					}
				);
			}

			auto warmup = Point {};
			auto unused = Opt<f64> {};
			ASSERT_NO_FATAL_FAILURE(sample(run, scatterRunOptions.front(), warmup, unused));

			for (auto repeat = 0uz; repeat < repeats; ++repeat) {
				for (auto k = 0uz; k < scatterRunOptions.size(); ++k) {
					const auto option = (repeat + k) % scatterRunOptions.size();
					auto& point = points[first + option];
					auto millis = Opt<f64> {};
					ASSERT_NO_FATAL_FAILURE(sample(run, scatterRunOptions[option], point, millis));
					point.medians[repeat] = *millis;
					point.takes[repeat] = point.takeMillis;
				}
			}
		}

		report(device(), "hydrate frame, all upload passes, ms", points, scatterRunOptions.size());
	}

	TEST_F(SceneUploadRunner, DISABLED_GrowthFrame1M) {
		if (debugBuild) {
			GTEST_SKIP() << debugRefusal;
		}

		auto scatter = gpu::ScatterPipeline {};
		auto timestamps = engine::graphics::TimestampPool { device(), 2u };
		auto point = Point {
			.configuration = std::format("growth from {} + {}", growthInstances, growthAdded),
			.option = "-",
			.singleFrame = true
		};
		for (auto repeat = 0uz; repeat < repeats; ++repeat) {
			auto state = UploadState { device(), { .initialInstances = growthInstances } };
			ASSERT_TRUE(state.add(growthInstances));
			{
				auto uploads = state.tables->takeUploads();
				std::ignore = submit({ .scene = uploads, .geometry = {} }, { .readback = false })->read();
				ASSERT_FALSE(HasFailure());
				state.tables->accept(std::move(uploads));
			}

			const auto before = state.tables->generation(SceneTable::eInstanceTransform);
			ASSERT_TRUE(state.add(growthAdded));
			const auto millis = timedFrame(*state.tables, &scatter, timestamps, {}, point);
			ASSERT_TRUE(millis.has_value());
			// a frame without growth is not the measurement
			ASSERT_NE(state.tables->generation(SceneTable::eInstanceTransform), before);
			point.medians[repeat] = *millis;
			point.takes[repeat] = point.takeMillis;

			auto added = Vector<size_t>(growthAdded);
			std::iota(added.begin(), added.end(), size_t { growthInstances });
			const auto serial = state.tables->lastDrawnSerial();
			point.exact = point.exact && state.exact(frame(*state.tables), added, serial);
			ASSERT_FALSE(HasFailure());
		}

		report(device(), "growth frame, all upload passes, ms", { &point, 1uz }, 1uz);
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

	UploadState::UploadState(ref<const sptr<Device>> device_, GpuSceneBudget budget_) :
		queue(make_smr<RetireQueue>()) {
		// nothing may be deferred
		budget_.uploadBytesPerFrame = 512uLL * (growthInstances + growthAdded);
		tables = make_uptr<GpuSceneTables>(queue, device_, budget_);
	}

	UploadState::~UploadState() {
		tables.reset();
		queue->drain();
	}

	bool UploadState::add(const u32 count_) {
		const auto first = ids.size();
		ids.resize(first + count_);
		heights.resize(first + count_);
		const auto centres = Vector<math::fvec3>(groupSize, math::fvec3 { 0.F });
		for (auto done = 0u; done < count_; done += groupSize) {
			const auto size = std::min(groupSize, count_ - done);
			const auto group = tables->allocateGroup(
				math::ivec3 { 0 },
				true,
				std::span { centres }.first(size),
				std::span { ids }.subspan(first + done, size)
			);
			if (not group.has_value()) {
				return false;
			}
		}
		for (auto at = first; at < ids.size(); ++at) {
			write(at, false);
		}
		return true;
	}

	bool UploadState::addDynamic(const u32 count_) {
		const auto first = ids.size();
		ids.resize(first + count_);
		heights.resize(first + count_);
		for (auto at = first; at < ids.size(); ++at) {
			const auto id = tables->allocateDynamic();
			if (not id.has_value()) {
				return false;
			}

			ids[at] = *id;
			write(at, false);
		}
		return true;
	}

	void UploadState::write(const size_t at_, const bool teleported_) {
		heights[at_] += 1.F;
		auto world = math::fmat4 { 1.F };
		world[3] = math::fvec4 { static_cast<f32>(at_), heights[at_], 0.F, 1.F };
		materials.resize(ids.size());
		writeInstance(
			*tables,
			ids[at_],
			{ .world = world, .materialBase = materials[at_], .teleported = teleported_ }
		);
	}

	bool UploadState::exact(ref<const Words> words_, std::span<const size_t> changed_, const u32 serial_) const {
		const auto& transforms = words_[static_cast<u32>(SceneTable::eInstanceTransform)];
		for (auto at = 0uz; at < ids.size(); ++at) {
			const auto transform = recordAt<InstanceTransform>(transforms, ids[at].index);
			if (transform.row0.w != static_cast<f32>(at) || transform.row1.w != heights[at]) {
				return false;
			}
		}
		return std::ranges::all_of(
			changed_,
			[&](const size_t at_) {
				auto world = math::fmat4 { 1.F };
				world[3] = math::fvec4 { static_cast<f32>(at_), heights[at_], 0.F, 1.F };
				const auto refs = InstanceRefs {
					.materialBase = materials[at_],
					.flags = static_cast<u32>(InstanceFlag::eVisible) | static_cast<u32>(InstanceFlag::eCastShadow) |
						static_cast<u32>(InstanceFlag::eUniformScale)
				};
				// a spawn or a teleport has no motion: previous is the current transform
				return sameRecords(words_, ids[at_].index, world, world, serial_, refs);
			}
		);
	}

	bool sameRecords(
		ref<const Words> words_,
		const u32 slot_,
		ref<const math::fmat4> world_,
		ref<const math::fmat4> previous_,
		const u32 stamp_,
		ref<const InstanceRefs> refs_
	) {
		const auto holds = [&]<typename Record_>(const SceneTable table_, ref<const Record_> expected_) {
			const auto held = recordAt<Record_>(words_[static_cast<u32>(table_)], slot_);
			using Bytes = std::array<u32, sizeof(Record_) / sizeof(u32)>;
			return std::bit_cast<Bytes>(held) == std::bit_cast<Bytes>(expected_);
		};
		const auto rowsOf = [](ref<const math::fmat4> matrix_) {
			return InstanceTransform {
				.row0 = { matrix_[0].x, matrix_[1].x, matrix_[2].x, matrix_[3].x },
				.row1 = { matrix_[0].y, matrix_[1].y, matrix_[2].y, matrix_[3].y },
				.row2 = { matrix_[0].z, matrix_[1].z, matrix_[2].z, matrix_[3].z }
			};
		};
		return holds(SceneTable::eInstanceTransform, rowsOf(world_)) &&
			holds(SceneTable::eInstancePrevious, rowsOf(previous_)) &&
			holds(SceneTable::eInstanceStamps, stamp_) && holds(SceneTable::eInstanceRefs, refs_);
	}

	u64 bytesOf(ref<const SceneUploads> uploads_) {
		auto bytes = uploads_.moves.size() * sizeof(ScatterEntry);
		for (const auto& upload : uploads_.tables) {
			bytes += upload.bytes.size();
		}
		return bytes;
	}

	f64 millisSince(const std::chrono::steady_clock::time_point start_) {
		return std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - start_).count();
	}

	f64 percentileOf(Vector<f64> samples_, const u32 percent_) {
		std::ranges::sort(samples_);
		return samples_[(samples_.size() - 1uz) * percent_ / 100u];
	}

	void report(ref<const sptr<Device>> device_, const StringView title_, const std::span<const Point> points_, const size_t options_) {
		const auto properties = device_->vkPhysicalDevice().getProperties2<
			vk::PhysicalDeviceProperties2, vk::PhysicalDeviceDriverProperties>();
		const auto& driver = properties.get<vk::PhysicalDeviceDriverProperties>();
		const auto gpuName = std::format(
			"{}, {} {}",
			properties.get<vk::PhysicalDeviceProperties2>().properties.deviceName.data(),
			driver.driverName.data(),
			driver.driverInfo.data()
		);
		const auto spreadOf = [](ref<const Point> point_) {
			const auto [low, high] = std::ranges::minmax(point_.medians);
			return high - low;
		};

		std::cout << title_ << "; take is takeUploads wall time on one uncontended thread\n"
			<< "| Configuration | Option | GPU | Clock state | Repeats | Median ms | Spread ms | Wins | Min win margin ms "
			<< "| Faster | Worst p95 ms | Exact | Upload bytes | Take ms |\n|---|---|---|---|---|---|---|---|---|---|---|---|---|---|\n";
		for (auto at = 0uz; at < points_.size(); ++at) {
			const auto& point = points_[at];
			const auto& reference = points_[at - at % options_];
			auto wins = String { "-" };
			auto margin = String { "-" };
			auto faster = String { "-" };
			if (&point != &reference) {
				auto won = 0uz;
				auto least = std::numeric_limits<f64>::max();
				for (auto i = 0uz; i < repeats; ++i) {
					won += point.medians[i] < reference.medians[i];
					least = std::min(least, reference.medians[i] - point.medians[i]);
				}
				wins = std::format("{}", won);
				margin = std::format("{:.4f}", least);
				if (won == repeats && least > std::max(spreadOf(point), spreadOf(reference))) {
					faster = point.option;
				}
			}
			const auto worst = point.singleFrame ?
				String { "-" } :
				String { std::format("{:.4f}", std::ranges::max(point.p95s)) };
			EXPECT_TRUE(point.exact) << point.configuration << ", " << point.option;

			std::cout << std::format(
				"| {} | {} | {} | not read | {} | {:.4f} | {:.4f} | {} | {} | {} | {} | {} | {} | {:.3f} |\n",
				point.configuration,
				point.option,
				gpuName,
				repeats,
				percentileOf(Vector<f64> { point.medians.begin(), point.medians.end() }, 50u),
				spreadOf(point),
				wins,
				margin,
				faster,
				worst,
				point.exact ? "yes" : "no",
				point.bytes,
				percentileOf(Vector<f64> { point.takes.begin(), point.takes.end() }, 50u)
			);
		}
		std::cout.flush();
	}
}
