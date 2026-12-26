#include "pch.h"

/**/

#include "PanelTestKit.hpp"

import Editor.UI.Main;
import Editor.UI.Panel;
import Engine.ACS;
import Engine.Cell;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Engine.Scene;
import std;

using namespace hg::engine;
using namespace hg::engine::cell;
using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto cave = LayerId { 1u };

		class NullRegisterContext final : public IComponentRegisterContext {
		public:
			void add(ptr<HierarchyComponent>) override {}

			void add(ref<const ComponentHierarchy>) override {}

			void remove(ptr<HierarchyComponent>) override {}

			void remove(ref<const ComponentHierarchy>) override {}
		};

		class NullScene final : public scene::SceneBase {
		private:
			NullRegisterContext _ctx;

		public:
			void prepare() override {}

			void cleanup() override {}

			void broadcast(scene::SceneBroadcastFlags) override {}

			void update(scene::SceneUpdateFlags) override {}

			void postprocess(scene::ScenePostProcessFlags) override {}

			bool add(const ptr<SceneComponent>) override { return false; }

			bool remove(const ptr<const SceneComponent>) override { return false; }

			nmpt<IComponentRegisterContext> registerContext() noexcept override { return &_ctx; }

			bool hasSceneSystem(const ptr<const MetaClass>) const noexcept override { return false; }

			nmpt<scene::SceneSystemBase> getSceneSystem(size_t) const noexcept override { return nullptr; }

			nmpt<scene::SceneSystemBase> getSceneSystem(const ptr<const MetaClass>) const noexcept override { return nullptr; }
		};

		/* Every load finishes at the next drain and a cell has no groups, so a pinned cell turns active in a few steps. */
		class InstantBackend final : public CellBackend {
		private:
			Vector<ResidentSlot> _loading;

		public:
			bool beginLoad(CellKey, const ResidentSlot slot_, ref<const ManifestRow>, ref<const math::vec3>) override {
				_loading.push_back(slot_);
				return true;
			}

			void cancelLoad(const ResidentSlot slot_) override {
				std::erase(_loading, slot_);
			}

			void drainCompleted(FnRef<void(ResidentSlot, bool, u64)> fn_) override {
				for (const auto slot : _loading) {
					fn_(slot, true, 1uLL);
				}
				_loading.clear();
			}

			u64 bytesInFlight() const noexcept override { return 0uLL; }

			GroupOutcome activateNextGroup(ResidentSlot, ref<const math::WorldPosition>) override {
				return GroupOutcome::eNone;
			}

			bool destroyNextMembers(ResidentSlot, u32) override { return true; }

			bool release(ResidentSlot) override { return true; }
		};

		[[nodiscard]] CellKey keyOf(const s32 x_, const LayerId layer_ = surfaceLayer);

		[[nodiscard]] ManifestRow rowOf(const CellKey key_, const LevelGuid level_);

		void collectTexts(ref<const sptr<Widget>> from_, ref<Vector<string>> out_);

		/* The card holds one wrapper: layer buttons, stats line, then one line per cell (its text and its pin button). */
		[[nodiscard]] Vector<Vector<string>> cellLines(ref<const CellViewController> controller_);
	}

	TEST(CellViewModel, ShowsStatesForSelectedLayer) {
		auto backend = InstantBackend {};

		const auto root = core::make_root_like_level();
		auto levels = DenseSet<Arci<core::Level>> {};
		levels.insert(clone(root));
		auto universe = make_uptr<core::Universe>(make_uptr<NullScene>(), ::hg::move(levels));
		auto& cellStreaming = universe->getCellStreaming();

		auto manifest = CellManifest {};
		ASSERT_TRUE(manifest.addLayer(LayerDesc { cave, "cave", -512.F, -16.F }).has_value());
		for (const auto x : { 0, 1, 2 }) {
			manifest.upsert(rowOf(keyOf(x), root->guid()));
		}
		manifest.upsert(rowOf(keyOf(0, cave), root->guid()));
		manifest.upsert(rowOf(keyOf(5, cave), root->guid()));
		cellStreaming.setManifest(::hg::move(manifest));
		cellStreaming.setBackend(backend);

		auto model = CellViewModel {};
		model.setCellStreaming(std::addressof(cellStreaming));
		EXPECT_EQ(model.viewportTarget(), StreamTarget::eActive);

		model.pin(keyOf(0));
		model.pin(keyOf(1));
		for (auto i = 0; i < 16; ++i) {
			cellStreaming.step();
		}
		model.refresh();

		ASSERT_EQ(model.rows().size(), 3uz);
		const auto active = std::ranges::count_if(model.rows(), [](const auto& row_) { return row_.state == CellState::eActive; });
		EXPECT_EQ(active, 2);
		EXPECT_EQ(model.rows()[2].key, keyOf(2));
		EXPECT_EQ(model.rows()[2].state, CellState::eUnloaded);
		EXPECT_EQ(model.rows()[0].level, root->guid());
		EXPECT_EQ(model.rows()[0].members, 0u);
		EXPECT_FALSE(model.rows()[0].dirty);
		EXPECT_TRUE(model.rows()[0].flags & CellFlag::ePinned);

		model.selectLayer(cave);
		ASSERT_EQ(model.rows().size(), 2uz);
		for (const auto& row : model.rows()) {
			EXPECT_EQ(row.key.layer, cave);
			EXPECT_EQ(row.state, CellState::eUnloaded);
		}

		model.setInspect(true);
		EXPECT_EQ(model.viewportTarget(), StreamTarget::eLoaded);

		model.unpin(keyOf(0));
		model.unpin(keyOf(1));
		for (auto i = 0; i < 128; ++i) {
			cellStreaming.step();
		}
		universe.reset();
	}

	TEST(CellViewModel, ForgetUniverseDropsItsCellStreaming) {
		const auto root = core::make_root_like_level();
		auto levels = DenseSet<Arci<core::Level>> {};
		levels.insert(clone(root));
		auto universe = make_uptr<core::Universe>(make_uptr<NullScene>(), ::hg::move(levels));
		auto otherLevels = DenseSet<Arci<core::Level>> {};
		otherLevels.insert(clone(root));
		auto other = make_uptr<core::Universe>(make_uptr<NullScene>(), ::hg::move(otherLevels));

		auto manifest = CellManifest {};
		manifest.upsert(rowOf(keyOf(0), root->guid()));
		universe->getCellStreaming().setManifest(::hg::move(manifest));

		auto model = CellViewModel {};
		model.setCellStreaming(std::addressof(universe->getCellStreaming()));
		universe->getCellStreaming().step();
		model.refresh();
		ASSERT_EQ(model.rows().size(), 1uz);

		model.forgetUniverse(*other);
		EXPECT_NE(model.cellStreaming(), nullptr);

		model.forgetUniverse(*universe);
		universe.reset();
		EXPECT_EQ(model.cellStreaming(), nullptr);
		EXPECT_TRUE(model.rows().empty());
		EXPECT_FALSE(model.stats().has_value());
		model.pin(keyOf(0));
		model.refresh();
		EXPECT_TRUE(model.rows().empty());
	}

	TEST(CellViewController, ViewFollowsPinUnpinAndLayerSelection) {
		auto backend = InstantBackend {};
		const auto root = core::make_root_like_level();
		auto levels = DenseSet<Arci<core::Level>> {};
		levels.insert(clone(root));
		auto universe = make_uptr<core::Universe>(make_uptr<NullScene>(), ::hg::move(levels));
		auto& cellStreaming = universe->getCellStreaming();

		auto manifest = CellManifest {};
		ASSERT_TRUE(manifest.addLayer(LayerDesc { cave, "cave", -512.F, -16.F }).has_value());
		manifest.upsert(rowOf(keyOf(0), root->guid()));
		manifest.upsert(rowOf(keyOf(1), root->guid()));
		manifest.upsert(rowOf(keyOf(5, cave), root->guid()));
		cellStreaming.setManifest(::hg::move(manifest));
		cellStreaming.setBackend(backend);
		cellStreaming.step();

		auto editor = EditorUiModel {};
		const auto controller = makeCellView({ .editorUiModel = editor });
		EXPECT_TRUE(cellLines(*controller).empty());
		auto host = FieldHost {};
		host.show(controller->getView().main);

		editor.scene.instance.set(nmpt<core::Universe> { universe.get() });
		host.tick();
		ASSERT_EQ(controller->getModel().cellStreaming(), std::addressof(cellStreaming));

		const auto expectViewMatchesRows = [&](const size_t count_) {
			const auto rows = controller->getModel().rows();
			const auto lines = cellLines(*controller);
			ASSERT_EQ(rows.size(), count_);
			ASSERT_EQ(lines.size(), count_);
			for (auto i = 0uz; i < count_; ++i) {
				const auto pinned = static_cast<bool>(rows[i].flags & CellFlag::ePinned);
				EXPECT_TRUE(lines[i][0].starts_with(std::format("[{}, {}]", rows[i].key.coord.x, rows[i].key.coord.z))) << lines[i][0];
				EXPECT_EQ(lines[i][0].contains(" pinned"), pinned) << lines[i][0];
				EXPECT_EQ(lines[i][1], pinned ? "Unpin" : "Pin");
			}
		};
		const auto stepAndRefresh = [&] {
			for (auto i = 0; i < 128; ++i) {
				cellStreaming.step();
			}
			controller->onRefresh();
		};

		controller->onPin(keyOf(1));
		stepAndRefresh();
		expectViewMatchesRows(2uz);
		EXPECT_TRUE(controller->getModel().rows()[1].flags & CellFlag::ePinned);

		controller->onUnpin(keyOf(1));
		stepAndRefresh();
		expectViewMatchesRows(2uz);
		EXPECT_FALSE(controller->getModel().rows()[1].flags & CellFlag::ePinned);

		controller->onSelectLayer(cave);
		EXPECT_EQ(controller->getModel().layer(), cave);
		expectViewMatchesRows(1uz);

		controller->onInspect(true);
		EXPECT_EQ(controller->getModel().viewportTarget(), StreamTarget::eLoaded);

		editor.scene.instance.set(nmpt<core::Universe> { nullptr });
		host.tick();
		EXPECT_EQ(controller->getModel().cellStreaming(), nullptr);
		expectViewMatchesRows(0uz);
	}

	TEST(CellViewController, RefreshShowsTheCurrentUniverse) {
		auto backend = InstantBackend {};
		const auto root = core::make_root_like_level();
		auto levels = DenseSet<Arci<core::Level>> {};
		levels.insert(clone(root));
		auto universe = make_uptr<core::Universe>(make_uptr<NullScene>(), ::hg::move(levels));
		auto& cellStreaming = universe->getCellStreaming();

		auto manifest = CellManifest {};
		ASSERT_TRUE(manifest.addLayer(LayerDesc { cave, "cave", -512.F, -16.F }).has_value());
		manifest.upsert(rowOf(keyOf(0), root->guid()));
		manifest.upsert(rowOf(keyOf(5, cave), root->guid()));
		cellStreaming.setManifest(::hg::move(manifest));
		cellStreaming.setBackend(backend);
		cellStreaming.step();

		auto editor = EditorUiModel {};
		const auto controller = makeCellView({ .editorUiModel = editor });

		editor.scene.instance.set(nmpt<core::Universe> { universe.get() });
		controller->onRefresh();
		EXPECT_EQ(controller->getModel().cellStreaming(), std::addressof(cellStreaming));
		EXPECT_EQ(cellLines(*controller).size(), 1uz);

		/* A refresh of the same universe keeps the selected layer. */
		controller->onSelectLayer(cave);
		controller->onRefresh();
		EXPECT_EQ(controller->getModel().layer(), cave);
		EXPECT_EQ(cellLines(*controller).size(), 1uz);
	}

	TEST(CellViewController, PanelOutlivesTheController) {
		const auto root = core::make_root_like_level();
		auto levels = DenseSet<Arci<core::Level>> {};
		levels.insert(clone(root));
		auto universe = make_uptr<core::Universe>(make_uptr<NullScene>(), ::hg::move(levels));

		auto editor = EditorUiModel {};
		auto controller = makeCellView({ .editorUiModel = editor });
		auto host = FieldHost {};
		host.show(controller->getView().main);

		controller.reset();
		/* The panel stays mounted, its watch must not reach the dead controller. */
		editor.scene.instance.set(nmpt<core::Universe> { universe.get() });
		host.tick();
		host.reflow();
	}

	/*
	 * Every public call of the model is one critical section on its mutex, so the order of whole calls is the model
	 * of the attach, read and detach protocol. All merges of the ui and engine sequences are walked here; that each
	 * call really takes the lock is only smoke tested by the two threaded tests below.
	 */
	TEST(CellViewModel, EveryOrderOfUiCallsAndUniverseTeardown) {
		enum class Engine { eStep, eForget, eReset };

		constexpr auto engineOps = std::array { Engine::eStep, Engine::eForget, Engine::eReset };
		constexpr auto uiOps = 4uz;
		auto engineTurns = std::array<bool, uiOps + engineOps.size()> { false, false, false, false, true, true, true };
		auto orders = 0uz;

		do {
			const auto root = core::make_root_like_level();
			auto levels = DenseSet<Arci<core::Level>> {};
			levels.insert(clone(root));
			auto universe = make_uptr<core::Universe>(make_uptr<NullScene>(), ::hg::move(levels));
			auto manifest = CellManifest {};
			ASSERT_TRUE(manifest.addLayer(LayerDesc { cave, "cave", -512.F, -16.F }).has_value());
			manifest.upsert(rowOf(keyOf(0), root->guid()));
			universe->getCellStreaming().setManifest(::hg::move(manifest));
			universe->getCellStreaming().step();

			auto model = CellViewModel {};
			const auto unboundLeaf = model.leafSize();
			model.setCellStreaming(std::addressof(universe->getCellStreaming()));

			auto ui = 0uz;
			auto engine = 0uz;
			auto forgotten = false;
			for (const auto engineTurn : engineTurns) {
				if (engineTurn) {
					const auto op = engineOps[engine++];
					if (op == Engine::eStep) {
						universe->getCellStreaming().step();

					} else if (op == Engine::eForget) {
						model.forgetUniverse(*universe);
						forgotten = true;

					} else {
						universe.reset();
					}

				} else {
					switch (ui++) {
						case 0uz: model.pin(keyOf(0));
							break;
						case 1uz: model.refresh();
							break;
						case 2uz: model.selectLayer(surfaceLayer);
							break;
						default: model.unpin(keyOf(0));
							break;
					}
				}

				SCOPED_TRACE(std::format("order {} after ui {} and engine {}", orders, ui, engine));
				EXPECT_EQ(model.cellStreaming() == nullptr, forgotten);
				EXPECT_EQ(model.stats().has_value(), not forgotten);
				EXPECT_EQ(model.budgets().has_value(), not forgotten);
				EXPECT_EQ(model.layers().empty(), forgotten);
				if (forgotten) {
					EXPECT_EQ(model.leafSize(), unboundLeaf);
					EXPECT_TRUE(model.rows().empty());
				}
			}
			++orders;
		} while (std::ranges::next_permutation(engineTurns).found);

		EXPECT_EQ(orders, 35uz);
	}

	/* Smoke test of the locking; the protocol order is covered above. */
	TEST(CellViewModel, PinFromAnotherThreadWhileStepping) {
		auto backend = InstantBackend {};
		const auto root = core::make_root_like_level();
		auto levels = DenseSet<Arci<core::Level>> {};
		levels.insert(clone(root));
		auto universe = make_uptr<core::Universe>(make_uptr<NullScene>(), ::hg::move(levels));
		auto& cellStreaming = universe->getCellStreaming();

		auto manifest = CellManifest {};
		for (const auto x : { 0, 1, 2, 3 }) {
			manifest.upsert(rowOf(keyOf(x), root->guid()));
		}
		cellStreaming.setManifest(::hg::move(manifest));
		cellStreaming.setBackend(backend);

		auto model = CellViewModel {};
		model.setCellStreaming(std::addressof(cellStreaming));

		/* The ui thread starts after the first step and the stepping goes on until it is done, so both overlap. */
		auto stepped = std::latch { 1 };
		auto done = std::atomic_bool { false };
		auto ui = std::jthread {
			[&model, &stepped, &done] {
				stepped.wait();
				for (auto i = 0; i < 2000; ++i) {
					model.pin(keyOf(i % 4));
					model.refresh();
					std::ignore = model.stats();
				}
				done.store(true);
			}
		};
		cellStreaming.step();
		stepped.count_down();
		while (not done.load()) {
			cellStreaming.step();
		}
		ui.join();
		for (auto i = 0; i < 16; ++i) {
			cellStreaming.step();
		}

		model.refresh();
		ASSERT_EQ(model.rows().size(), 4uz);
		for (const auto& row : model.rows()) {
			EXPECT_EQ(row.state, CellState::eActive);
		}

		for (const auto x : { 0, 1, 2, 3 }) {
			model.unpin(keyOf(x));
		}
		for (auto i = 0; i < 128; ++i) {
			cellStreaming.step();
		}
		universe.reset();
	}

	/* Smoke test of the locking against a real second thread. */
	TEST(CellViewModel, ForgetUniverseRacesReaders) {
		const auto root = core::make_root_like_level();
		auto levels = DenseSet<Arci<core::Level>> {};
		levels.insert(clone(root));
		auto universe = make_uptr<core::Universe>(make_uptr<NullScene>(), ::hg::move(levels));
		auto manifest = CellManifest {};
		ASSERT_TRUE(manifest.addLayer(LayerDesc { cave, "cave", -512.F, -16.F }).has_value());
		manifest.upsert(rowOf(keyOf(0), root->guid()));
		universe->getCellStreaming().setManifest(::hg::move(manifest));
		universe->getCellStreaming().step();

		auto model = CellViewModel {};
		const auto unboundLeaf = model.leafSize();
		model.setCellStreaming(std::addressof(universe->getCellStreaming()));

		/* One pass completes before the unbind, the last one starts after the destruction. */
		auto reading = std::latch { 1 };
		auto released = std::atomic_bool { false };
		auto reader = std::jthread {
			[&model, &reading, &released] {
				for (auto first = true, last = false; not last; first = false) {
					last = released.load();
					std::ignore = model.leafSize();
					std::ignore = model.layers();
					std::ignore = model.cellStreaming();
					std::ignore = model.stats();
					model.refresh();
					if (first) {
						reading.count_down();
					}
				}
			}
		};
		reading.wait();

		model.forgetUniverse(*universe);
		/* The reader keeps reading while the cell streaming is destroyed; it must only see the unbound model. */
		universe.reset();
		released.store(true);
		reader.join();

		EXPECT_EQ(model.cellStreaming(), nullptr);
		EXPECT_TRUE(model.layers().empty());
		EXPECT_EQ(model.leafSize(), unboundLeaf);
		EXPECT_TRUE(model.rows().empty());
	}

	TEST(CellViewModel, StatsAndBudgetsFollowCellStreaming) {
		auto model = CellViewModel {};
		EXPECT_FALSE(model.stats().has_value());
		EXPECT_FALSE(model.budgets().has_value());

		const auto root = core::make_root_like_level();
		auto levels = DenseSet<Arci<core::Level>> {};
		levels.insert(clone(root));
		auto universe = make_uptr<core::Universe>(make_uptr<NullScene>(), ::hg::move(levels));
		auto& cellStreaming = universe->getCellStreaming();
		auto manifest = CellManifest {};
		manifest.upsert(rowOf(keyOf(0), root->guid()));
		cellStreaming.setManifest(::hg::move(manifest));

		model.setCellStreaming(std::addressof(cellStreaming));
		cellStreaming.step();
		model.refresh();
		ASSERT_TRUE(model.stats().has_value());
		ASSERT_TRUE(model.budgets().has_value());
		EXPECT_EQ(model.budgets()->activationBudget, cellStreaming.streamer().budgets().activationBudget);

		model.forgetUniverse(*universe);
		universe.reset();
		EXPECT_FALSE(model.budgets().has_value());
	}

	/**/

	namespace {
		CellKey keyOf(const s32 x_, const LayerId layer_) {
			return CellKey { CellCoord { x_, 0 }, layer_ };
		}

		ManifestRow rowOf(const CellKey key_, const LevelGuid level_) {
			return ManifestRow { .key = key_, .level = level_, .locator = "cell.bin", .packageBytes = 1uLL, .actorCount = 0u, .yMin = 0.F, .yMax = 1.F };
		}

		void collectTexts(ref<const sptr<Widget>> from_, ref<Vector<string>> out_) {
			if (const auto text = Cast<uikit::Text>(from_); text != nullptr) {
				out_.push_back(text->getText());
			}

			if (const auto children = from_->children(); children != nullptr) {
				for (const auto& child : *children) {
					collectTexts(child, out_);
				}
			}
		}

		Vector<Vector<string>> cellLines(ref<const CellViewController> controller_) {
			const auto wrapper = controller_.getView().main->children()->front();
			const auto cells = (*wrapper->children())[2];
			auto lines = Vector<Vector<string>> {};
			for (const auto& line : *cells->children()) {
				collectTexts(line, lines.emplace_back());
			}
			return lines;
		}
	}
}
