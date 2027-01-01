#include "pch.h"

/**/

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"

import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Heliogrim.Actors;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	class PropertySearch :
		public PropertyPanel {
	protected:
		VolatileActor<> _actor = spawnActor<HierarchyComponent, CameraComponent>();

	protected:
		void SetUp() override {
			PropertyPanel::SetUp();
			showThemed();
			WindowManager::get()->registerWindow(host->window);
			select(_actor);
		}

		[[nodiscard]] sptr<uikit::SearchField> field() const {
			return allOf<uikit::SearchField>(controller->getView().main).front();
		}

		/* Types into the empty field and lets the filter run. */
		void search(const StringView text_) {
			typeSearch(*host, controller->getView().main, text_);
			host->frames(3u);
		}

		void escape() {
			::hg::discard = WindowManager::get()->route(
				host->window,
				engine::input::event::KeyboardEvent { engine::input::key::escape, true, 0u }
			);
			host->reflow();
		}

		void moveTo(const f32 x_) {
			place(_actor, x_);
		}

		static void place(ref<const VolatileActor<>> actor_, const f32 x_) {
			auto root = ptr<HierarchyComponent> {};
			for (auto* const component : actor_->getComponents()) {
				if (auto* const hierarchy = Cast<HierarchyComponent>(component);
					hierarchy != nullptr && (root == nullptr || hierarchy->serial() < root->serial())) {
					root = hierarchy;
				}
			}
			::hg::test::place(root, x_);
		}

		/* The labels of the shown rows, as "section/label". */
		[[nodiscard]] std::vector<std::string> shownRows() const {
			auto result = std::vector<std::string> {};
			for (const auto& section : sections()) {
				for (const auto& row : allOf<uikit::FieldRow>(section)) {
					if (row->label() != nullptr && isShown(row)) {
						result.push_back(
							titleOf(section) + "/" + std::string { row->label()->labelText()->getText() }
						);
					}
				}
			}
			return result;
		}

		[[nodiscard]] std::vector<std::string> shownSections() const {
			auto result = std::vector<std::string> {};
			for (const auto& section : sections()) {
				if (isShown(section)) {
					result.push_back(titleOf(section));
				}
			}
			return result;
		}

		/* The titles which show a mark: the marked text is in them. */
		[[nodiscard]] std::vector<std::string> titleMarks() const {
			auto result = std::vector<std::string> {};
			for (const auto& section : sections()) {
				const auto title = textOf(section, editor::ui::EditorUiComponentNames::sectionTitle);
				const auto part = StringView { title->highlighted() };
				if (not part.empty() && findIgnoringCase(titleOf(section), part).has_value()) {
					result.push_back(titleOf(section));
				}
			}
			return result;
		}

		/* What the name of each shown row has marked, empty without a mark. */
		[[nodiscard]] std::vector<std::string> marks() const {
			auto result = std::vector<std::string> {};
			for (const auto& row : allOf<uikit::FieldRow>(controller->getView().main)) {
				if (row->label() != nullptr && isShown(row)) {
					result.emplace_back(StringView { row->label()->labelText()->highlighted() });
				}
			}
			return result;
		}

		/* The input of the row with this label in the section. */
		[[nodiscard]] sptr<Widget> input(const u32 section_, const StringView label_) const {
			return inputOf(sections()[section_], label_);
		}

		[[nodiscard]] sptr<uikit::InputFloat> positionX() const {
			return std::static_pointer_cast<uikit::InputVec>(input(1u, "Position"))->axis(0u);
		}

		[[nodiscard]] sptr<uikit::FieldRow> row(const u32 section_, const StringView label_) const {
			for (const auto& row : allOf<uikit::FieldRow>(sections()[section_])) {
				if (row->label() != nullptr && StringView { row->label()->labelText()->getText() } == label_) {
					return row;
				}
			}
			return nullptr;
		}

		/* Moves the mouse pointer there, which a click alone does not. */
		void pointAt(const math::ivec2 at_) {
			::hg::discard = WindowManager::get()->route(
				host->window,
				engine::input::event::MouseMoveEvent { math::fvec2 { at_ }, math::fvec2 { 0.F }, 0u, 0u }
			);
			host->reflow();
		}

		/* Tall enough to click every header. */
		void tall() {
			host->resize(math::vec2 { 320.F, 2000.F });
		}

		/* Clicks the header of a section or of an "Advanced" part. */
		void click(ref<const sptr<Widget>> fold_) {
			host->reflow();
			pressAt(*host, middleOf(childOf(fold_, 0uz)));
		}

		[[nodiscard]] static bool isClosed(ref<const sptr<Widget>> fold_) {
			return Cast<editor::ui::Collapse>(fold_)->isCollapsed();
		}

		[[nodiscard]] sptr<Widget> advancedOfCamera() const {
			return childOf(childOf(sections().back(), 1uz), 1uz);
		}

		void setAspect(const f32 aspect_) {
			auto camera = ptr<CameraComponent> {};
			for (auto* const component : _actor->getComponents()) {
				if (auto* const candidate = Cast<CameraComponent>(component)) {
					camera = candidate;
				}
			}
			ASSERT_NE(camera, nullptr);
			camera->setAspectRatio(aspect_);
			host->frames(6u);
		}

		/* The message below the sections. */
		[[nodiscard]] sptr<Widget> noMatch() const {
			return findText(controller->getView().main, "No property matches.");
		}

		/* A text change which leaves the focus where it is. */
		void searchInPlace(const StringView text_) {
			field()->onSearch(text_);
			host->frames(3u);
		}

		/* The count in the header of each shown section. */
		[[nodiscard]] std::vector<std::string> counts() const {
			auto result = std::vector<std::string> {};
			for (const auto& section : sections()) {
				if (isShown(section)) {
					result.emplace_back(
						textOf(childOf(section, 0uz), editor::ui::EditorUiComponentNames::sectionTrailing)->getText()
					);
				}
			}
			return result;
		}

		[[nodiscard]] std::string total() const {
			return std::string { textOf(field(), uikit::UikitComponentNames::searchTrailing)->getText() };
		}

		[[nodiscard]] std::vector<math::vec4> rects() const {
			auto result = std::vector<math::vec4> {};
			const auto add = [&result](ref<const sptr<Widget>> widget_) {
				const auto& state = widget_->getLayoutState();
				result.emplace_back(
					state.layoutOffset.x,
					state.layoutOffset.y,
					state.layoutSize.x,
					state.layoutSize.y
				);
			};
			for (const auto& section : sections()) {
				add(section);
				for (const auto& row : allOf<uikit::FieldRow>(section)) {
					add(row);
				}
			}
			return result;
		}
	};

	using Rows = std::vector<std::string>;

	/**/
	const auto scaleRows = [] {
		return Rows { "Local Transform \xC2\xB7 Hierarchy/Scale", "Local Transform \xC2\xB7 Camera/Scale" };
	};

	TEST_F(PropertySearch, FindsByName) {
		ASSERT_GT(shownRows().size(), 1uz);

		search("scale");

		EXPECT_EQ(shownRows(), scaleRows());
		EXPECT_EQ(shownSections(), (Rows { "Local Transform \xC2\xB7 Hierarchy", "Local Transform \xC2\xB7 Camera" }));
		EXPECT_EQ(marks(), (Rows { "scale", "scale" }));
	}

	TEST_F(PropertySearch, FindsByValue) {
		moveTo(123.F);
		host->frames(6u);
		ASSERT_GT(shownRows().size(), 1uz);

		search("123");

		EXPECT_EQ(shownRows(), (Rows { "Global Transform/Position", "Local Transform \xC2\xB7 Hierarchy/Position" }));
	}

	TEST_F(PropertySearch, SectionTitleShowsAllItsRows) {
		auto transforms = shownRows();
		std::erase_if(transforms, [](const std::string& row_) { return not row_.contains("Transform"); });
		ASSERT_FALSE(transforms.empty());

		search("transform");

		EXPECT_EQ(shownRows(), transforms);
		EXPECT_EQ(shownSections().size(), 3uz);
		EXPECT_EQ(
			titleMarks(),
			(Rows { "Global Transform", "Local Transform \xC2\xB7 Hierarchy", "Local Transform \xC2\xB7 Camera" })
		);
		EXPECT_EQ(marks(), Rows(transforms.size(), "transform"));

		const auto color = textOf(sections().front(), editor::ui::EditorUiComponentNames::sectionTitle)
			->getStyleAttributes()
			.valueOf<attr::TextStyle::highlightColor>();
		/* Colors are in bytes. */
		EXPECT_FLOAT_EQ(color.a, 0.22F * 255.F);

		escape();
		EXPECT_EQ(titleMarks(), Rows {});
		EXPECT_EQ(shownSections().size(), 4uz);

		search("transform");
		searchInPlace("");
		EXPECT_EQ(titleMarks(), Rows {});
	}

	TEST_F(PropertySearch, SectionTitleHitKeepsAdvancedClosed) {
		tall();
		const auto cameraRows = [this] {
			auto rows = shownRows();
			std::erase_if(rows, [](const std::string& row_) { return not row_.starts_with("Camera/"); });
			return rows;
		};
		click(advancedOfCamera());
		const auto all = cameraRows();
		click(advancedOfCamera());
		ASSERT_LT(cameraRows().size(), all.size());

		search("camera");

		EXPECT_TRUE(isShown(advancedOfCamera()));
		EXPECT_TRUE(isClosed(advancedOfCamera()));

		click(advancedOfCamera());
		EXPECT_EQ(cameraRows(), all);
	}

	TEST_F(PropertySearch, SectionTitleHitClosesAdvancedAgain) {
		tall();
		search("c");
		ASSERT_FALSE(isClosed(advancedOfCamera()));

		searchInPlace("camera");

		EXPECT_TRUE(isClosed(advancedOfCamera()));
	}

	TEST_F(PropertySearch, SectionTitleHitKeepsAdvancedTheUserOpened) {
		tall();
		click(advancedOfCamera());
		search("c");

		searchInPlace("camera");

		EXPECT_FALSE(isClosed(advancedOfCamera()));
	}

	TEST_F(PropertySearch, ClickOnAdvancedOfATitleHitStays) {
		tall();
		search("camera");

		click(advancedOfCamera());
		host->frames(12u);

		EXPECT_FALSE(isClosed(advancedOfCamera()));
	}

	TEST_F(PropertySearch, SectionTitleCountsAsOneHit) {
		tall();
		click(sections().front());
		ASSERT_TRUE(isClosed(sections().front()));

		search("transform");

		EXPECT_EQ(counts(), (Rows { "1 hit", "1 hit", "1 hit" }));
		EXPECT_EQ(total(), "3 hits");
		EXPECT_FALSE(isClosed(sections().front()));
		host->frames(6u);
		EXPECT_FALSE(isShown(noMatch()));

		escape();
		EXPECT_TRUE(isClosed(sections().front()));
		EXPECT_EQ(total(), "");
	}

	TEST_F(PropertySearch, SectionTitleAndItsRowBothCount) {
		/* "al" is in the titles "Global" and "Local" and in the row "Scale". */
		search("al");

		EXPECT_EQ(counts(), (Rows { "1 hit", "2 hits", "2 hits" }));
		EXPECT_EQ(total(), "5 hits");
	}

	TEST_F(PropertySearch, CaseAndOuterBlanksAreIgnored) {
		search("  SCALE ");

		EXPECT_EQ(shownRows(), scaleRows());
	}

	TEST_F(PropertySearch, OnlyBlanksIsNoSearch) {
		const auto all = shownRows();
		search("scale");
		ASSERT_NE(shownRows(), all);
		escape();

		search("   ");

		EXPECT_EQ(shownRows(), all);
		EXPECT_EQ(marks(), Rows(all.size()));
	}

	TEST_F(PropertySearch, NoGapOrLineIsLeft) {
		const auto list = sections().front()->parent();
		const auto before = list->getLayoutState().layoutSize.y;

		search("field");

		ASSERT_EQ(shownSections(), (Rows { "Camera" }));
		const auto& section = sections().back()->getLayoutState();
		EXPECT_LT(list->getLayoutState().layoutSize.y, before);
		EXPECT_FLOAT_EQ(list->getLayoutState().layoutSize.y, section.layoutSize.y);
		EXPECT_FLOAT_EQ(list->getLayoutState().layoutOffset.y, section.layoutOffset.y);
	}

	TEST_F(PropertySearch, ChangedValueEntersAndLeaves) {
		moveTo(1.F);
		host->frames(6u);
		search("123");
		ASSERT_EQ(shownRows(), Rows {});
		EXPECT_EQ(total(), "");

		moveTo(123.F);
		host->frames(6u);
		EXPECT_EQ(shownRows(), (Rows { "Global Transform/Position", "Local Transform \xC2\xB7 Hierarchy/Position" }));
		EXPECT_EQ(counts(), (Rows { "1 hit", "1 hit" }));
		EXPECT_EQ(total(), "2 hits");

		moveTo(1.F);
		host->frames(6u);
		EXPECT_EQ(shownRows(), Rows {});
		EXPECT_EQ(total(), "0 hits");
	}

	TEST_F(PropertySearch, CountsRowsPerSection) {
		const auto titles = shownSections().size();

		/* Position and Rotation of each transform, Projection of the camera. */
		search("tion");

		EXPECT_EQ(counts(), (Rows { "2 hits", "2 hits", "2 hits", "1 hit" }));
		EXPECT_EQ(total(), "7 hits");

		escape();
		EXPECT_EQ(counts(), Rows(titles));
		EXPECT_EQ(total(), "");

		/* Two axes of a row match, it counts once. */
		moveTo(123.F);
		host->frames(6u);
		type(*std::static_pointer_cast<uikit::InputVec>(input(1u, "Position"))->axis(1u), "123");
		host->frames(6u);
		search("123");

		EXPECT_EQ(counts(), (Rows { "1 hit", "1 hit" }));
		EXPECT_EQ(total(), "2 hits");
	}

	TEST_F(PropertySearch, FieldInUseStays) {
		const auto x = positionX();
		WindowManager::get()->focus(host->window, x);
		x->setEditText("7");

		searchInPlace("scale");

		EXPECT_EQ(
			shownRows(),
			(Rows {
				"Local Transform \xC2\xB7 Hierarchy/Position",
				"Local Transform \xC2\xB7 Hierarchy/Scale",
				"Local Transform \xC2\xB7 Camera/Scale"
			})
		);
		EXPECT_EQ(counts(), (Rows { "1 hit", "1 hit" }));
		EXPECT_EQ(total(), "2 hits");
		EXPECT_TRUE(x->isDirty());
		EXPECT_EQ(x->value(), 0.0);

		WindowManager::get()->focus(host->window, field());
		host->frames(6u);
		EXPECT_EQ(shownRows(), scaleRows());
	}

	TEST_F(PropertySearch, FocusedHeaderStays) {
		const auto header = childOf(sections().front(), 0uz);
		WindowManager::get()->focus(host->window, header);

		searchInPlace("scale");

		EXPECT_EQ(shownSections().front(), "Global Transform");
		EXPECT_EQ(shownRows(), scaleRows());

		WindowManager::get()->focus(host->window, field());
		host->frames(6u);
		EXPECT_EQ(shownSections().size(), 2uz);
	}

	TEST_F(PropertySearch, ScrubIsNotCut) {
		moveTo(123.F);
		host->frames(6u);
		search("123");
		const auto x = positionX();
		const auto at = middleOf(x);
		const auto& manager = WindowManager::get();
		const auto drag = [&](const int by_) {
			::hg::discard = manager->route(
				host->window,
				engine::input::event::MouseMoveEvent {
					math::fvec2 { static_cast<f32>(at.x + by_), static_cast<f32>(at.y) }, math::fvec2 { 0.F }, 1u, 0u
				}
			);
			host->frames(6u);
		};

		::hg::discard = manager->route(host->window, engine::input::event::MouseButtonEvent { at, 1u, true, 0u });
		drag(400);
		const auto first = x->value();
		ASSERT_NE(std::floor(first), 123.0);
		EXPECT_TRUE(isShown(x));

		drag(800);
		EXPECT_NE(x->value(), first);
		EXPECT_TRUE(isShown(x));

		/* Released, without the focus and the pointer, the row has nothing left to hold it. */
		const auto released = math::ivec2 { at.x + 800, at.y };
		::hg::discard = manager->route(
			host->window,
			engine::input::event::MouseButtonEvent { released, 1u, false, 0u }
		);
		manager->focus(host->window, field());
		::hg::discard = manager->route(
			host->window,
			engine::input::event::MouseMoveEvent { math::fvec2 { 1.F, 1.F }, math::fvec2 { 0.F }, 0u, 0u }
		);
		host->frames(6u);
		EXPECT_FALSE(isShown(x));
	}

	TEST_F(PropertySearch, OpenMenuStays) {
		const auto actor = spawnActor<HierarchyComponent, StaticGeometryComponent>();
		select(actor);
		host->frames(3u);
		/* The row of the mesh is below the default height. */
		host->resize(math::vec2 { 320.F, 2000.F });
		host->frames(1u);
		const auto menu = std::static_pointer_cast<editor::ui::InputSelect>(
			inputOf(controller->getView().main, "Mesh")
		);
		ASSERT_NE(menu, nullptr);

		/* The asset list needs the asset module, an empty menu opens all the same. */
		const auto stub = menu->onSelectMenu(
			[](const auto&) { return EventResponse::eHandled; }
		);
		/* Handles count up and listeners run in that order, so all added before the stub are below it. */
		for (auto earlier = decltype(stub) {}; earlier < stub; ++earlier) {
			::hg::discard = menu->dropOnSelectMenu(earlier);
		}
		pressAt(*host, middleOf(menu));
		host->reflow();
		const auto& manager = WindowManager::get();
		ASSERT_TRUE(manager->hasOpenPopup(host->window.get()));

		/* Without the focus only the open list holds the row. */
		manager->focus(host->window, field());
		searchInPlace("scale");
		host->frames(6u);

		EXPECT_TRUE(isShown(menu));
		EXPECT_TRUE(manager->hasOpenPopup(host->window.get()));
		EXPECT_EQ(total(), "2 hits");

		pressAt(*host, math::ivec2 { 1, 1 });
		manager->focus(host->window, field());
		host->frames(6u);

		ASSERT_FALSE(manager->hasOpenPopup(host->window.get()));
		EXPECT_FALSE(isShown(menu));
	}

	TEST_F(PropertySearch, OpenContextMenuStillWorks) {
		moveTo(123.F);
		host->frames(6u);
		search("123");
		const auto row = allOf<editor::ui::ContextMenuProvider>(sections()[1]).front();
		ASSERT_TRUE(isShown(row));
		const auto service = editor::ui::service::ContextService {};
		row->openContextMenu(service, host->window, math::vec2 { middleOf(row) });
		host->reflow();
		const auto& manager = WindowManager::get();
		ASSERT_TRUE(manager->hasOpenPopup(host->window.get()));

		moveTo(55.F);
		host->frames(6u);
		const auto item = findText(host->window, "Reset X");
		ASSERT_NE(item, nullptr);
		pressAt(*host, middleOf(item));
		host->frames(6u);

		EXPECT_EQ(positionX()->value(), 0.0);
		EXPECT_FALSE(isShown(row));
		EXPECT_EQ(total(), "0 hits");
	}

	TEST_F(PropertySearch, SteadySearchAllocatesNothing) {
		#if !defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "needs HG_ALLOC_GATE";
		#endif
		auto assets = GeometryAssets {};
		const auto actor = spawnActor<HierarchyComponent, StaticGeometryComponent>();
		auto component = ptr<StaticGeometryComponent> {};
		for (auto* const candidate : actor->getComponents()) {
			if (auto* const mesh = Cast<StaticGeometryComponent>(candidate)) {
				component = mesh;
			}
		}
		ASSERT_NE(component, nullptr);
		component->setStaticGeometry(assets.make(1u));
		tall();
		select(actor);
		const auto section = sections().back();
		/* The panel knows no such asset, so its row shows and searches the id: long enough that a copy needs memory. */
		auto guid = std::string {};
		for (const auto& it : allOf<uikit::Text>(section)) {
			auto text = std::string { StringView { it->getText() } };
			if (std::ranges::count(text, '-') == 3) {
				guid = std::move(text);
			}
		}
		ASSERT_GT(guid.size(), 32uz);
		click(section);
		ASSERT_TRUE(isClosed(section));

		const auto measure = [this] {
			for (auto i = 0; i < 4; ++i) {
				host->tick(std::chrono::milliseconds { 250 });
			}

			const auto before = allocations();
			for (auto i = 0; i < 20; ++i) {
				host->tick(std::chrono::milliseconds { 250 });
			}
			return allocations() - before;
		};

		search(StringView { guid.c_str() });
		ASSERT_FALSE(isClosed(section));
		ASSERT_EQ(total(), "1 hit");
		EXPECT_EQ(measure(), 0u);

		searchInPlace("no-property-of-this-actor-contains-this!");
		host->frames(6u);
		ASSERT_TRUE(isShown(noMatch()));
		EXPECT_EQ(measure(), 0u);
	}

	TEST_F(PropertySearch, EverythingReturns) {
		const auto rows = shownRows();
		const auto before = rects();
		search("scale");
		ASSERT_NE(rects(), before);

		escape();

		EXPECT_EQ(shownRows(), rows);
		EXPECT_EQ(rects(), before);
		EXPECT_EQ(marks(), Rows(rows.size()));
	}

	TEST_F(PropertySearch, RowUnderThePointerStays) {
		moveTo(123.F);
		host->frames(6u);
		search("123");
		const auto hovered = row(0u, "Position");
		ASSERT_NE(hovered, nullptr);
		pointAt(middleOf(hovered));
		ASSERT_TRUE(hovered->state().isHover());
		ASSERT_FALSE(hovered->isInUse());

		moveTo(1.F);
		host->frames(6u);

		EXPECT_EQ(shownRows(), (Rows { "Global Transform/Position" }));
		EXPECT_EQ(total(), "");

		pointAt(middleOf(field()));
		host->frames(6u);

		EXPECT_EQ(shownRows(), Rows {});
	}

	TEST_F(PropertySearch, NewTextHidesTheRowUnderThePointer) {
		moveTo(123.F);
		host->frames(6u);
		search("123");
		const auto hovered = row(0u, "Position");
		ASSERT_NE(hovered, nullptr);
		pointAt(middleOf(hovered));
		ASSERT_TRUE(hovered->state().isHover());

		searchInPlace("scale");

		EXPECT_EQ(shownRows(), scaleRows());
	}

	TEST_F(PropertySearch, ResetByMouseKeepsTheRow) {
		/* A transform has no default, the field of view has one. It is below the default height. */
		host->resize(math::vec2 { 320.F, 2000.F });
		for (auto* const component : _actor->getComponents()) {
			if (auto* const camera = Cast<CameraComponent>(component)) {
				camera->setFov(123.F);
			}
		}
		host->frames(6u);
		search("123");
		const auto used = row(3u, "Field of View");
		ASSERT_NE(used, nullptr);
		const auto fov = Cast<uikit::SliderField>(input(3u, "Field of View"));
		ASSERT_NE(fov, nullptr);
		pointAt(middleOf(used));
		ASSERT_TRUE(used->state().isHover());
		// Without a font the reset glyph has no line height, so neither has the reset button around it.
		const auto reset = used->label()->resetButton();
		reset->set<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, 16.F });
		host->frames(1u);
		ASSERT_TRUE(reset->isEnabled());
		ASSERT_GE(reset->getLayoutState().layoutSize.y, 16.F);
		const auto offset = used->getLayoutState().layoutOffset.y;

		pressAt(*host, middleOf(reset));
		host->frames(6u);

		ASSERT_NE(fov->number()->value(), 123.0);
		EXPECT_TRUE(isShown(used));
		EXPECT_EQ(used->getLayoutState().layoutOffset.y, offset);

		pointAt(middleOf(field()));
		WindowManager::get()->focus(host->window, field());
		host->frames(6u);

		EXPECT_FALSE(isShown(used));
	}

	TEST_F(PropertySearch, ValueHitMarksTheSliderNumber) {
		tall();
		for (auto* const component : _actor->getComponents()) {
			if (auto* const camera = Cast<CameraComponent>(component)) {
				camera->setFov(123.F);
			}
		}
		host->frames(6u);

		search("123");

		const auto fov = Cast<uikit::SliderField>(input(3u, "Field of View"));
		ASSERT_NE(fov, nullptr);
		auto marked = std::vector<std::string> {};
		for (const auto& text : allOf<uikit::Text>(fov->number())) {
			marked.emplace_back(StringView { text->highlighted() });
		}
		EXPECT_TRUE(std::ranges::contains(marked, std::string { "123" }));
	}

	TEST_F(PropertySearch, NoHitShowsTheMessage) {
		moveTo(1.F);
		host->frames(6u);
		ASSERT_NE(noMatch(), nullptr);

		search("123");

		EXPECT_FALSE(isShown(noMatch()));
		EXPECT_EQ(total(), "");

		host->frames(6u);
		EXPECT_TRUE(isShown(noMatch()));
		EXPECT_EQ(total(), "0 hits");

		moveTo(123.F);
		host->frames(6u);
		EXPECT_FALSE(isShown(noMatch()));
		EXPECT_EQ(total(), "2 hits");

		moveTo(1.F);
		host->frames(6u);
		ASSERT_TRUE(isShown(noMatch()));
		escape();
		EXPECT_FALSE(isShown(noMatch()));
		EXPECT_EQ(total(), "");
	}

	TEST_F(PropertySearch, SectionWithoutRowsShowsNoMessage) {
		properties->registerProperty({
			.debugName = "hollow",
			.section = "Hollow",
			.selector = ComponentTypeId { PointLightComponent::typeId },
			.view = [](ref<const editor::ui::service::PropertyContext>) -> sptr<Widget> {
				return editor::ui::service::makeRows();
			}
		});
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent>();
		select(actor);

		search("hollow");
		host->frames(6u);

		EXPECT_EQ(total(), "1 hit");
		EXPECT_FALSE(isShown(noMatch()));
	}

	TEST_F(PropertySearch, NoSelectionShowsNoMessage) {
		search("zzz");
		host->frames(6u);
		ASSERT_TRUE(isShown(noMatch()));

		model.scene.selected.set({});
		host->frames(6u);

		ASSERT_EQ(sections().size(), 0uz);
		EXPECT_FALSE(isShown(noMatch()));
		EXPECT_EQ(total(), "");
	}

	TEST_F(PropertySearch, ScrolledPanelShowsTheHits) {
		const auto box = controller->getView().container.lock();
		ASSERT_NE(box, nullptr);
		const auto first = row(0u, "Position");
		ASSERT_NE(first, nullptr);
		const auto top = first->getLayoutState().layoutOffset.y;
		box->invokeOnWheel(WheelEvent { math::ivec2 { 5, 200 }, math::vec2 { 0.F, -100000.F } });
		host->reflow();
		ASSERT_LT(first->getLayoutState().layoutOffset.y, top);

		search("scale");

		ASSERT_EQ(shownRows(), scaleRows());
		const auto& view = box->getLayoutState();
		for (const auto section : { 1u, 2u }) {
			const auto& state = row(section, "Scale")->getLayoutState();
			EXPECT_GE(state.layoutOffset.y, view.layoutOffset.y);
			EXPECT_LE(state.layoutOffset.y + state.layoutSize.y, view.layoutOffset.y + view.layoutSize.y);
		}
	}

	TEST_F(PropertySearch, NewMaterialRowIsFiltered) {
		GeometryAssets assets;
		const auto actor = spawnActor<HierarchyComponent, StaticGeometryComponent>();
		auto component = ptr<StaticGeometryComponent> {};
		for (auto* const candidate : actor->getComponents()) {
			if (auto* const geometry = Cast<StaticGeometryComponent>(candidate)) {
				component = geometry;
			}
		}
		ASSERT_NE(component, nullptr);
		::hg::discard = component->setStaticGeometry(assets.make(1u));
		select(actor);
		search("Position");
		const auto hits = shownRows();
		const auto rows = allOf<uikit::FieldRow>(controller->getView().main).size();

		::hg::discard = component->setStaticGeometry(assets.make(2u));
		host->frames(6u);

		ASSERT_GT(allOf<uikit::FieldRow>(controller->getView().main).size(), rows);
		EXPECT_EQ(shownRows(), hits);
	}

	TEST_F(PropertySearch, FindsValueInAClosedSection) {
		tall();
		moveTo(123.F);
		host->frames(6u);
		click(sections().front());
		ASSERT_TRUE(isClosed(sections().front()));

		search("123");

		EXPECT_FALSE(isClosed(sections().front()));
		EXPECT_EQ(shownRows(), (Rows { "Global Transform/Position", "Local Transform \xC2\xB7 Hierarchy/Position" }));
		auto marked = std::vector<std::string> {};
		for (const auto& text : allOf<uikit::Text>(input(0u, "Position"))) {
			marked.emplace_back(StringView { text->highlighted() });
		}
		EXPECT_EQ(marked, (Rows { "", "123", "", "", "123", "", "", "123", "" }));
	}

	TEST_F(PropertySearch, ValueThatAppearsOpensItsPart) {
		tall();
		click(sections().front());
		search("123");
		ASSERT_TRUE(isClosed(sections().front()));

		moveTo(123.F);
		host->frames(6u);

		EXPECT_FALSE(isClosed(sections().front()));
	}

	TEST_F(PropertySearch, FindsValueInNeverOpenedAdvanced) {
		setAspect(7.25F);
		ASSERT_TRUE(isClosed(advancedOfCamera()));

		search("7.25");

		EXPECT_FALSE(isClosed(advancedOfCamera()));
		EXPECT_EQ(shownRows(), (Rows { "Camera/Aspect" }));
	}

	TEST_F(PropertySearch, AdvancedWithoutAHitHides) {
		search("field");

		ASSERT_EQ(shownRows(), (Rows { "Camera/Field of View" }));
		EXPECT_FALSE(isShown(advancedOfCamera()));
		EXPECT_TRUE(isClosed(advancedOfCamera()));
	}

	TEST_F(PropertySearch, CountsAdvancedRows) {
		search("aspect");

		EXPECT_EQ(shownRows(), (Rows { "Camera/Aspect" }));
		EXPECT_EQ(counts(), (Rows { "1 hit" }));
		EXPECT_EQ(total(), "1 hit");
	}

	TEST_F(PropertySearch, MessageDoesNotFlash) {
		setAspect(7.25F);
		ASSERT_TRUE(isClosed(advancedOfCamera()));

		WindowManager::get()->focus(host->window, field());
		::hg::discard = WindowManager::get()->route(
			host->window,
			engine::input::event::TextInputEvent { String { "7.25" }, false }
		);
		for (auto frame = 0u; frame < 20u; ++frame) {
			host->frames(1u);
			EXPECT_FALSE(isShown(noMatch())) << "frame " << frame;
		}

		EXPECT_EQ(shownRows(), (Rows { "Camera/Aspect" }));
	}

	TEST_F(PropertySearch, FoldsReturnToTheRememberedState) {
		tall();
		click(sections().front());

		search("t");
		ASSERT_FALSE(isClosed(sections().front()));
		ASSERT_FALSE(isClosed(advancedOfCamera()));
		escape();

		EXPECT_TRUE(isClosed(sections().front()));
		EXPECT_FALSE(isClosed(sections()[1]));
		EXPECT_TRUE(isClosed(advancedOfCamera()));
	}

	TEST_F(PropertySearch, ClosedByHandStaysClosed) {
		tall();
		search("pos");

		click(sections().front());
		host->frames(12u);
		EXPECT_TRUE(isClosed(sections().front()));

		search("i");
		EXPECT_FALSE(isClosed(sections().front()));

		escape();
		EXPECT_TRUE(isClosed(sections().front()));
	}

	TEST_F(PropertySearch, HeaderClickedRightAfterALetterStaysClosed) {
		tall();
		typeSearch(*host, controller->getView().main, "pos");
		host->frames(1u);
		ASSERT_FALSE(isClosed(sections().front()));

		click(sections().front());
		host->frames(6u);

		EXPECT_TRUE(isClosed(sections().front()));
	}

	TEST_F(PropertySearch, ValueThatAppearsOpensItsAdvancedPart) {
		tall();
		search("7.25");
		ASSERT_TRUE(isClosed(advancedOfCamera()));

		setAspect(7.25F);
		ASSERT_FALSE(isClosed(advancedOfCamera()));

		click(advancedOfCamera());
		host->frames(12u);
		EXPECT_TRUE(isClosed(advancedOfCamera()));
	}

	TEST_F(PropertySearch, SameTextWithABlankChangesNothing) {
		tall();
		search("pos");
		click(sections().front());
		host->frames(6u);

		searchInPlace("pos ");

		EXPECT_TRUE(isClosed(sections().front()));
	}

	TEST_F(PropertySearch, FocusedAdvancedHeaderStays) {
		tall();
		const auto header = childOf(advancedOfCamera(), 0uz);
		WindowManager::get()->focus(host->window, header);

		searchInPlace("field");
		host->frames(6u);
		EXPECT_TRUE(isShown(header));

		WindowManager::get()->focus(host->window, field());
		host->frames(6u);
		EXPECT_FALSE(isShown(header));
	}

	TEST_F(PropertySearch, CollapseAllIsRemembered) {
		search("pos");

		controller->getView().sections->setAllCollapsed(true);
		host->frames(6u);
		ASSERT_TRUE(isClosed(sections().front()));
		ASSERT_TRUE(isClosed(advancedOfCamera()));
		escape();

		for (const auto& section : sections()) {
			EXPECT_TRUE(isClosed(section));
		}
		EXPECT_TRUE(isClosed(advancedOfCamera()));
	}

	TEST_F(PropertySearch, ExpandAllIsRemembered) {
		controller->getView().sections->setAllCollapsed(true);
		search("pos");

		controller->getView().sections->setAllCollapsed(false);
		host->frames(6u);
		escape();

		for (const auto& section : sections()) {
			EXPECT_FALSE(isClosed(section));
		}
		EXPECT_FALSE(isClosed(advancedOfCamera()));
	}

	TEST_F(PropertySearch, TypeChangeTakesItsOwnFolds) {
		const auto point = spawnActor<HierarchyComponent, PointLightComponent>();
		const auto spot = spawnActor<HierarchyComponent, SpotLightComponent>();
		tall();
		select(point);
		click(sections()[2]);
		ASSERT_TRUE(isClosed(sections()[2]));
		select(spot);
		ASSERT_FALSE(isClosed(sections()[2]));

		search("position");
		select(point);
		/* Only the search's end applies the folds of the new type. */
		EXPECT_FALSE(isClosed(sections()[2]));
		escape();

		EXPECT_TRUE(isClosed(sections()[2]));
	}

	TEST_F(PropertySearch, NewSectionStartsHidden) {
		search("pos");
		const auto before = sections().size();

		::hg::discard = _actor->addComponent<PointLightComponent>();
		for (auto frame = 0u; frame < 12u; ++frame) {
			host->frames(1u);
			for (const auto& section : sections()) {
				if (titleOf(section) == "Point Light") {
					EXPECT_FALSE(isShown(section)) << "frame " << frame;
				}
			}
		}

		ASSERT_GT(sections().size(), before);
		EXPECT_EQ(
			shownSections(),
			(Rows {
				"Global Transform",
				"Local Transform \xC2\xB7 Hierarchy",
				"Local Transform \xC2\xB7 Camera",
				"Local Transform \xC2\xB7 Point Light"
			})
		);
	}

	TEST_F(PropertySearch, ClosedPartsPauseAgain) {
		tall();
		click(sections().front());
		const auto x = std::static_pointer_cast<uikit::InputVec>(input(0u, "Position"))->axis(0u);
		search("pos");
		ASSERT_FALSE(isClosed(sections().front()));
		escape();

		moveTo(123.F);
		host->frames(6u);
		EXPECT_EQ(x->value(), 0.0);

		click(sections().front());
		host->frames(6u);
		EXPECT_EQ(x->value(), 123.0);
	}

	TEST_F(PropertySearch, NewSelectionShowsNoOldMessage) {
		const auto other = spawnActor<HierarchyComponent>();
		place(other, 123.F);
		search("123");
		host->frames(6u);
		ASSERT_TRUE(isShown(noMatch()));
		ASSERT_EQ(total(), "0 hits");

		model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { other.get() }));
		/* The watch of the view runs one frame after the selection changed. */
		host->frames(1u);
		for (auto i = 0; i < 12; ++i) {
			host->frames(1u);
			EXPECT_FALSE(isShown(noMatch())) << "frame " << i;
			EXPECT_NE(total(), "0 hits") << "frame " << i;
		}

		EXPECT_EQ(total(), "2 hits");
	}

	TEST_F(PropertySearch, MessageStaysWhileTyping) {
		search("no-hit");
		host->frames(6u);
		ASSERT_TRUE(isShown(noMatch()));
		ASSERT_EQ(total(), "0 hits");

		field()->onSearch("no-hit-either");
		for (auto i = 0; i < 40; ++i) {
			host->tick(std::chrono::milliseconds { 16 });
			EXPECT_TRUE(isShown(noMatch())) << "frame " << i;
			EXPECT_EQ(total(), "0 hits") << "frame " << i;
		}

		field()->onSearch("scale");
		for (auto i = 0; i < 40; ++i) {
			host->tick(std::chrono::milliseconds { 16 });
			const auto none = shownRows().empty();
			EXPECT_EQ(isShown(noMatch()), none) << "frame " << i;
			EXPECT_EQ(total() == "0 hits", none) << "frame " << i;
		}

		EXPECT_EQ(total(), "2 hits");
	}

	TEST_F(PropertySearch, TextStaysOnSelectionChange) {
		const auto other = spawnActor<HierarchyComponent>();
		search("scale");
		ASSERT_EQ(total(), "2 hits");

		select(other);
		host->frames(6u);

		EXPECT_EQ(field()->edit().text(), "scale");
		EXPECT_EQ(shownRows().size(), 1uz);
		EXPECT_EQ(marks(), (Rows { "scale" }));
		EXPECT_EQ(counts(), (Rows { "1 hit" }));
		EXPECT_EQ(total(), "1 hit");
	}

	TEST_F(PropertySearch, TypedTextGoesToTheOldActor) {
		const auto other = spawnActor<HierarchyComponent>();
		const auto x = positionX();
		WindowManager::get()->focus(host->window, x);
		x->setEditText("7");
		searchInPlace("scale");
		ASSERT_EQ(shownRows().size(), 3uz);

		select(other);
		host->frames(6u);

		/* The focused input stays over the change, so its row is shown without a hit. */
		EXPECT_EQ(shownRows(), (Rows { "Local Transform/Position", "Local Transform/Scale" }));
		EXPECT_EQ(total(), "1 hit");

		escape();
		select(_actor);
		EXPECT_EQ(positionX()->value(), 7.0);
		select(other);
		EXPECT_EQ(positionX()->value(), 0.0);
	}

	TEST_F(PropertySearch, ChipChoiceFilters) {
		search("scale");
		ASSERT_EQ(total(), "2 hits");
		const auto chips = chipsOf(controller->getView().main);
		ASSERT_GE(chips.size(), 3uz);

		host->reflow();
		pressAt(*host, middleOf(chips[2]));
		host->frames(6u);

		EXPECT_EQ(field()->edit().text(), "scale");
		EXPECT_EQ(shownRows().size(), 1uz);
		EXPECT_EQ(marks(), (Rows { "scale" }));
		EXPECT_EQ(total(), "1 hit");
	}

	TEST_F(PropertySearch, UnlockFilters) {
		const auto other = spawnActor<HierarchyComponent>();
		controller->getModel().setLocked(true, model.scene.selected, controller->getView().main);
		host->tick();
		search("scale");
		select(other);
		host->frames(6u);
		ASSERT_EQ(total(), "2 hits");

		controller->getModel().setLocked(false, model.scene.selected, controller->getView().main);
		host->frames(6u);

		EXPECT_EQ(field()->edit().text(), "scale");
		EXPECT_EQ(shownRows().size(), 1uz);
		EXPECT_EQ(total(), "1 hit");
	}

	TEST_F(PropertySearch, MessageFollowsTheSelection) {
		const auto without = spawnActor<HierarchyComponent>();
		search("field");
		ASSERT_EQ(total(), "1 hit");

		select(without);
		host->frames(12u);
		EXPECT_TRUE(isShown(noMatch()));
		EXPECT_EQ(shownRows(), Rows {});

		select(_actor);
		host->frames(12u);
		EXPECT_FALSE(isShown(noMatch()));
		EXPECT_EQ(shownRows(), (Rows { "Camera/Field of View" }));
	}

	TEST_F(PropertySearch, ActorGoneKeepsTheText) {
		auto gone = spawnActor<HierarchyComponent>();
		select(gone);
		search("scale");
		ASSERT_EQ(total(), "1 hit");

		gone.reset();
		host->frames(12u);
		ASSERT_EQ(sections().size(), 0uz);
		EXPECT_EQ(field()->edit().text(), "scale");

		select(_actor);
		host->frames(6u);
		EXPECT_EQ(shownRows(), scaleRows());
	}

	TEST_F(PropertySearch, OutlivesItsController) {
		const auto view = controller->getView().main;
		const auto kept = field();
		const auto& manager = WindowManager::get();
		const auto letter = [&](const StringView text_) {
			::hg::discard = manager->route(
				host->window,
				engine::input::event::TextInputEvent { String { text_ }, false }
			);
			host->frames(3u);
		};

		/* While the controller lives a typed letter filters. */
		const auto all = shownRows();
		search("q");
		ASSERT_NE(shownRows(), all);
		escape();
		search("q");

		controller.reset();

		letter("z");
		EXPECT_EQ(kept->edit().text(), "qz");
		escape();
		EXPECT_EQ(kept->edit().text(), "");
		host->frames(20u);
	}
}
