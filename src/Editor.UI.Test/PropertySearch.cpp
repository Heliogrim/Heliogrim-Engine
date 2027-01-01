#include "pch.h"

/**/

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"

import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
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
			auto root = ptr<HierarchyComponent> {};
			for (auto* const component : _actor->getComponents()) {
				if (auto* const hierarchy = Cast<HierarchyComponent>(component);
					hierarchy != nullptr && (root == nullptr || hierarchy->serial() < root->serial())) {
					root = hierarchy;
				}
			}
			auto next = root->getLocalTransform();
			next.location().setX(x_);
			root->setLocalTransform(next);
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

		moveTo(123.F);
		host->frames(6u);
		EXPECT_EQ(shownRows(), (Rows { "Global Transform/Position", "Local Transform \xC2\xB7 Hierarchy/Position" }));

		moveTo(1.F);
		host->frames(6u);
		EXPECT_EQ(shownRows(), Rows {});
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
}
