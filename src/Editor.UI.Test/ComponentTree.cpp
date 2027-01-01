#include "pch.h"

/**/

#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Engine.Reflow.Test/RouterFixture.hpp>

#include "PanelTestKit.hpp"

import Editor.UI;
import Editor.UI.Panel;
import Engine.ACS;
import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine;

namespace hg::test {
	namespace key = ::hg::engine::input::key;

	/* Root > (Lamp, Arm > Hand), opened in a popup of the probe `c`. */
	class ComponentTree :
		public ::ReflowModule::RouterFixture {
	public:
		sptr<editor::ui::ComponentTree> tree;
		sptr<uikit::ThemeProvider> provider;
		Vector<acs::ComponentSerial> picked;
		PopupHandle popup {};
		u32 closed = 0u;

	public:
		void SetUp() override {
			RouterFixture::SetUp();
			window->setClientSize(math::vec2 { 800.F, 600.F });
			c->focusable = true;
		}

		void open(const u32 shown_) {
			tree = editor::ui::makeComponentTree();
			tree->onPick = [this](ref<const acs::ComponentKey> key_) { picked.emplace_back(key_.serial); };
			tree->onClose = [this] { ++closed; };
			tree->setItems(items(), item(shown_, 0u, "").key);

			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(editor::ui::makeEditorTheme({}));
			provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(tree);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);

			tick(window);
			::hg::discard = mouse(5, 5, true);
			::hg::discard = mouse(5, 5, false);
			popup = router.openPopup(window, provider, PopupAnchor {}, c, None, {});
			settle();
		}

		[[nodiscard]] static Vector<editor::ui::ComponentTreeItem> items() {
			return {
				item(1u, 0u, "Root"),
				item(2u, 1u, "Lamp \xC2\xB7 Point Light"),
				item(3u, 1u, "Arm"),
				item(4u, 3u, "Hand \xC2\xB7 Mesh")
			};
		}

		void update(Vector<editor::ui::ComponentTreeItem> items_) {
			tree->setItems(::hg::move(items_), item(1u, 0u, "").key);
			settle();
		}

		[[nodiscard]] static editor::ui::ComponentTreeItem item(const u32 serial_, const u32 parent_, String label_) {
			auto result = editor::ui::ComponentTreeItem {};
			result.key.serial = static_cast<acs::ComponentSerial>(serial_);
			result.parent = static_cast<acs::ComponentSerial>(parent_);
			result.label = ::hg::move(label_);
			return result;
		}

		/* Closes the popup and lets go of every reference to the tree. */
		void drop() {
			router.closePopup(popup);
			provider.reset();
			tree.reset();
		}

		void settle() {
			runBindings();
			runBindings();
		}

		void press(const u32 key_) {
			::hg::discard = key(key_);
			settle();
		}

		void type(const StringView text_) {
			::hg::discard = text(text_);
			settle();
		}

		/* A tree view has no meta class to Cast to:
		 * it is what follows the search field and the gap, unless a text is. */
		[[nodiscard]] sptr<editor::ui::ComponentTree::tree_type> view() const {
			const auto fields = allOf<uikit::SearchField>(tree);
			const auto last = fields.front()->parent()->children()->back();
			return Cast<uikit::Text>(last) ? nullptr : std::static_pointer_cast<editor::ui::ComponentTree::tree_type>(last);
		}

		[[nodiscard]] Vector<sptr<engine::reflow::TreeItem>> rows() const {
			auto result = Vector<sptr<engine::reflow::TreeItem>> {};
			if (const auto shown = view()) {
				// TreeItem has no meta class either; the children of a tree view are its rows.
				for (const auto& row : *shown->children()) {
					result.emplace_back(std::static_pointer_cast<engine::reflow::TreeItem>(row));
				}
			}
			return result;
		}

		/* The label of a row is its last text. */
		[[nodiscard]] Vector<String> names() const {
			auto result = Vector<String> {};
			for (const auto& row : rows()) {
				const auto label = allOf<uikit::Text>(row).back()->getText();
				result.emplace_back(label.substr(0uz, label.find(' ')));
			}
			return result;
		}

		[[nodiscard]] String highlighted() const {
			const auto shown = view();
			const auto cursor = shown ? shown->cursor() : None;
			return cursor ? cursor->label.substr(0uz, cursor->label.find(' ')) : String {};
		}

		[[nodiscard]] static math::vec2 centreOf(ref<const sptr<Widget>> widget_) {
			const auto& layout = widget_->getLayoutState();
			return layout.layoutOffset + layout.layoutSize / 2.F;
		}

		void click(ref<const sptr<Widget>> widget_) {
			clickAt(centreOf(widget_));
		}

		/* By position, for a click which drops the widget: it must not be held meanwhile. */
		void clickAt(const math::vec2 at_) {
			const auto x = static_cast<s32>(at_.x);
			const auto y = static_cast<s32>(at_.y);
			::hg::discard = mouse(x, y, true, 1u);
			::hg::discard = mouse(x, y, false, 1u);
			settle();
		}
	};

	TEST_F(ComponentTree, TheTreeHasItsSize) {
		open(1u);

		EXPECT_FLOAT_EQ(tree->getLayoutState().layoutSize.x, 260.F);
		EXPECT_FLOAT_EQ(tree->getLayoutState().layoutSize.y, 320.F);

		// The popup less its padding on both sides
		const auto field = allOf<uikit::SearchField>(tree).front()->getContent();
		EXPECT_FLOAT_EQ(field->getLayoutState().layoutSize.x, 244.F);
	}

	TEST_F(ComponentTree, NestsByParent) {
		open(1u);

		EXPECT_EQ(names(), (Vector<String> { "Root", "Lamp", "Arm", "Hand" }));
		auto levels = Vector<u32> {};
		for (const auto& row : rows()) {
			levels.emplace_back(row->getLevel());
		}
		EXPECT_EQ(levels, (Vector<u32> { 0u, 1u, 1u, 2u }));
	}

	TEST_F(ComponentTree, RowContentStandsClearOfTheHighlightEnds) {
		open(1u);
		constexpr auto pad = 8.F;

		const auto shown = rows();
		ASSERT_EQ(shown.size(), 4uz);
		for (const auto& row : shown) {
			const auto& bounds = row->getLayoutState();
			const auto label = allOf<uikit::Text>(row).back();
			const auto& name = label->getLayoutState();
			EXPECT_FLOAT_EQ(name.layoutOffset.x + name.layoutSize.x, bounds.layoutOffset.x + bounds.layoutSize.x - pad);
			EXPECT_EQ(label->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::end);
			const auto padding = label->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
			EXPECT_FLOAT_EQ(padding.x + padding.y + padding.z + padding.w, 0.F);
		}

		const auto arrow = allOf<uikit::ActionButton>(shown[0]).front();
		EXPECT_FLOAT_EQ(arrow->getLayoutState().layoutOffset.x, shown[0]->getLayoutState().layoutOffset.x + pad);

		// "Lamp" has no arrow, "Arm" beside it has one
		EXPECT_FLOAT_EQ(
			allOf<uikit::Text>(shown[1]).back()->getLayoutState().layoutOffset.x,
			allOf<uikit::Text>(shown[2]).back()->getLayoutState().layoutOffset.x
		);
	}

	TEST_F(ComponentTree, FilterKeepsAncestors) {
		open(1u);
		type("hand");

		EXPECT_EQ(names(), (Vector<String> { "Root", "Arm", "Hand" }));
		auto dimmed = Vector<u8> {};
		for (const auto& row : rows()) {
			const auto label = allOf<uikit::Text>(row).back();
			dimmed.emplace_back(label->getStaticClassList().contains("component-tree-dim") ? 1u : 0u);
		}
		EXPECT_EQ(dimmed, (Vector<u8> { 1u, 1u, 0u }));
	}

	TEST_F(ComponentTree, FilterFindsTypes) {
		open(1u);
		type("point");

		EXPECT_EQ(names(), (Vector<String> { "Root", "Lamp" }));
		EXPECT_EQ(highlighted(), "Lamp");

		press(key::enter);
		EXPECT_EQ(picked, (Vector<acs::ComponentSerial> { static_cast<acs::ComponentSerial>(2u) }));
	}

	TEST_F(ComponentTree, ARetypedFilterHighlightsTheHit) {
		open(1u);
		type("handx");
		press(key::backspace);

		EXPECT_EQ(highlighted(), "Hand");
		press(key::enter);
		EXPECT_EQ(picked, (Vector<acs::ComponentSerial> { static_cast<acs::ComponentSerial>(4u) }));
	}

	TEST_F(ComponentTree, AFilterOpensTheFoldedHit) {
		open(4u);
		click(allOf<uikit::ActionButton>(rows()[2]).front());
		type("hand");

		EXPECT_EQ(highlighted(), "Hand");
		press(key::enter);
		EXPECT_EQ(picked, (Vector<acs::ComponentSerial> { static_cast<acs::ComponentSerial>(4u) }));
	}

	TEST_F(ComponentTree, EnterWithoutAHighlightPicksNothing) {
		open(1u);
		type("hand");
		click(allOf<uikit::ActionButton>(rows()[1]).front());
		press(key::enter);

		EXPECT_EQ(highlighted(), "");
		EXPECT_TRUE(picked.empty());
	}

	TEST_F(ComponentTree, AnUpdateKeepsFoldsAndHighlight) {
		open(2u);
		click(allOf<uikit::ActionButton>(rows()[2]).front());
		update(items());

		EXPECT_EQ(names(), (Vector<String> { "Root", "Lamp", "Arm" }));
		EXPECT_EQ(highlighted(), "Lamp");
	}

	TEST_F(ComponentTree, AnUpdateKeepsTheFilter) {
		open(1u);
		type("hand");
		update(items());

		EXPECT_EQ(names(), (Vector<String> { "Root", "Arm", "Hand" }));
		EXPECT_EQ(highlighted(), "Hand");
	}

	TEST_F(ComponentTree, AnUpdateMayDropTheHighlightedItem) {
		open(2u);
		auto next = items();
		next.erase(next.begin() + 1);
		update(::hg::move(next));

		EXPECT_EQ(names(), (Vector<String> { "Root", "Arm", "Hand" }));
		EXPECT_EQ(highlighted(), "");
	}

	TEST_F(ComponentTree, AnUpdateMayMoveAnItem) {
		open(4u);
		auto next = items();
		next[3] = item(4u, 1u, "Hand \xC2\xB7 Mesh");
		update(::hg::move(next));

		auto levels = Vector<u32> {};
		for (const auto& row : rows()) {
			levels.emplace_back(row->getLevel());
		}
		EXPECT_EQ(levels, (Vector<u32> { 0u, 1u, 1u, 1u }));
		EXPECT_EQ(highlighted(), "Hand");
	}

	TEST_F(ComponentTree, AnUpdateOpensTheWayToANewHit) {
		open(1u);
		type("hand");
		auto next = items();
		next.emplace_back(item(5u, 2u, "Handle"));
		update(::hg::move(next));

		EXPECT_EQ(names(), (Vector<String> { "Root", "Lamp", "Handle", "Arm", "Hand" }));
	}

	TEST_F(ComponentTree, AnUpdateDoesNotScroll) {
		open(1u);
		auto next = items();
		for (auto serial = 5u; serial < 40u; ++serial) {
			next.emplace_back(item(serial, 1u, "More"));
		}
		update(next);

		const auto shown = view();
		const auto& last = rows().back()->getLayoutState();
		shown->scrollTo(last.layoutOffset, last.layoutSize);
		shown->markAsPending(true, true);
		settle();
		const auto top = rows().front()->getLayoutState().layoutOffset.y;
		ASSERT_LT(top, shown->getLayoutState().layoutOffset.y);

		update(::hg::move(next));

		EXPECT_FLOAT_EQ(rows().front()->getLayoutState().layoutOffset.y, top);
	}

	TEST_F(ComponentTree, AClearedFilterScrollsToTheHighlight) {
		open(1u);
		auto next = items();
		for (auto serial = 5u; serial < 40u; ++serial) {
			next.emplace_back(item(serial, 1u, "More"));
		}
		next.emplace_back(item(40u, 1u, "Zed"));
		update(::hg::move(next));
		type("zed");
		ASSERT_EQ(highlighted(), "Zed");

		press(key::escape);

		ASSERT_EQ(highlighted(), "Zed");
		const auto& bounds = view()->getLayoutState();
		const auto& row = rows().back()->getLayoutState();
		EXPECT_LE(row.layoutOffset.y + row.layoutSize.y, bounds.layoutOffset.y + bounds.layoutSize.y);
	}

	TEST_F(ComponentTree, ItemsInAParentCycleStay) {
		open(1u);
		auto next = items();
		next.emplace_back(item(5u, 5u, "Self"));
		next.emplace_back(item(6u, 7u, "Ping"));
		next.emplace_back(item(7u, 6u, "Pong"));
		update(::hg::move(next));
		type("p");

		EXPECT_TRUE(std::ranges::contains(names(), String { "Ping" }));
		EXPECT_TRUE(std::ranges::contains(names(), String { "Pong" }));
		press(key::escape);
		type("self");
		EXPECT_EQ(names(), (Vector<String> { "Self" }));
	}

	TEST_F(ComponentTree, NoHitShowsAText) {
		open(1u);
		type("zzz");

		EXPECT_TRUE(rows().empty());
		EXPECT_TRUE(
			std::ranges::any_of(
				allOf<uikit::Text>(tree),
				[](ref<const sptr<uikit::Text>> text_) { return text_->getText() == "No component matches."; }
			)
		);
	}

	TEST_F(ComponentTree, ArrowsMoveTheHighlight) {
		open(2u);
		EXPECT_EQ(highlighted(), "Lamp");

		press(key::down);
		EXPECT_EQ(highlighted(), "Arm");
		type("hand");
		EXPECT_EQ(names(), (Vector<String> { "Root", "Arm", "Hand" }));
		EXPECT_EQ(highlighted(), "Hand");
	}

	TEST_F(ComponentTree, FirstDownHighlightsTheFirstRow) {
		open(9u);
		EXPECT_EQ(highlighted(), "");

		press(key::down);
		EXPECT_EQ(highlighted(), "Root");
	}

	TEST_F(ComponentTree, EnterPicksTheHighlight) {
		open(2u);
		type("hand");
		press(key::enter);

		EXPECT_EQ(picked, (Vector<acs::ComponentSerial> { static_cast<acs::ComponentSerial>(4u) }));
	}

	TEST_F(ComponentTree, LeftAndRightMoveTheCaret) {
		open(3u);
		type("a");
		const auto field = allOf<uikit::SearchField>(tree).front();
		auto typed = String {};
		field->onSearch = [&typed, forward = field->onSearch](const StringView text_) {
			typed.assign(text_);
			forward(text_);
		};

		press(key::left);
		EXPECT_EQ(names(), (Vector<String> { "Root", "Lamp", "Arm", "Hand" }));
		type("L");
		EXPECT_EQ(typed, "La");
		EXPECT_EQ(names(), (Vector<String> { "Root", "Lamp" }));

		press(key::right);
		EXPECT_EQ(names(), (Vector<String> { "Root", "Lamp" }));
		type("m");
		EXPECT_EQ(typed, "Lam");
		EXPECT_EQ(names(), (Vector<String> { "Root", "Lamp" }));
	}

	TEST_F(ComponentTree, ChevronFolds) {
		open(1u);
		const auto focus = window->getFocusTarget();

		/* Chevrons: Root, then Arm. */
		const auto chevrons = allOf<uikit::ActionButton>(tree);
		ASSERT_GE(chevrons.size(), 2uz);
		click(allOf<uikit::ActionButton>(rows()[2]).front());

		EXPECT_EQ(names(), (Vector<String> { "Root", "Lamp", "Arm" }));
		EXPECT_TRUE(picked.empty());
		EXPECT_EQ(window->getFocusTarget(), focus);
	}

	TEST_F(ComponentTree, TheClosedArrowSitsAPixelAboveTheOpenOne) {
		open(1u);
		// Middle of the text of Arm's arrow, from the top of its row
		const auto arrow = [this] {
			const auto row = rows()[2];
			const auto button = allOf<uikit::ActionButton>(row).front();
			const auto& state = allOf<uikit::Text>(button).front()->getLayoutState();
			return state.layoutOffset.y + state.layoutSize.y * 0.5F - row->getLayoutState().layoutOffset.y;
		};

		const auto opened = arrow();
		click(allOf<uikit::ActionButton>(rows()[2]).front());
		EXPECT_EQ(arrow(), opened - 1.F);
	}

	TEST_F(ComponentTree, CompositionKeepsItsKeys) {
		open(2u);
		::hg::discard = router.route(window, input::event::TextInputEvent { String { "a" }, true });
		settle();
		press(key::down);
		// Enter ends the composition in the field, so it comes last
		press(key::enter);

		EXPECT_TRUE(picked.empty());
		EXPECT_EQ(highlighted(), "Lamp");
	}

	TEST_F(ComponentTree, EscapeClearsThenCloses) {
		open(1u);
		tree->onClose = [this] { router.closePopup(popup); };
		type("hand");

		press(key::escape);
		EXPECT_EQ(names().size(), 4uz);
		EXPECT_TRUE(router.hasOpenPopup(window.get()));

		press(key::escape);
		EXPECT_FALSE(router.hasOpenPopup(window.get()));
		EXPECT_EQ(window->getFocusTarget(), c);
	}

	TEST_F(ComponentTree, APickMayClosePopup) {
		open(1u);
		const auto gone = wptr<editor::ui::ComponentTree> { tree };
		tree->onPick = [this](ref<const acs::ComponentKey> key_) {
			picked.emplace_back(key_.serial);
			drop();
		};
		const auto at = centreOf(rows()[1]);
		const auto x = static_cast<s32>(at.x);
		const auto y = static_cast<s32>(at.y);
		::hg::discard = mouse(x, y, true, 1u);
		EXPECT_TRUE(gone.expired());
		::hg::discard = mouse(x, y, false, 1u);
		settle();

		EXPECT_EQ(picked, (Vector<acs::ComponentSerial> { static_cast<acs::ComponentSerial>(2u) }));
		EXPECT_FALSE(router.hasOpenPopup(window.get()));
		EXPECT_EQ(window->getFocusTarget(), c);
	}

	TEST_F(ComponentTree, AnEnterMayClosePopup) {
		open(4u);
		const auto gone = wptr<editor::ui::ComponentTree> { tree };
		tree->onPick = [this](ref<const acs::ComponentKey> key_) {
			picked.emplace_back(key_.serial);
			drop();
		};
		press(key::enter);

		EXPECT_EQ(picked, (Vector<acs::ComponentSerial> { static_cast<acs::ComponentSerial>(4u) }));
		EXPECT_TRUE(gone.expired());
		EXPECT_FALSE(router.hasOpenPopup(window.get()));
		EXPECT_EQ(window->getFocusTarget(), c);
	}

	TEST_F(ComponentTree, AnEscapeMayClosePopup) {
		open(1u);
		const auto gone = wptr<editor::ui::ComponentTree> { tree };
		tree->onClose = [this] {
			++closed;
			drop();
		};
		press(key::escape);

		EXPECT_EQ(closed, 1u);
		EXPECT_TRUE(gone.expired());
		EXPECT_FALSE(router.hasOpenPopup(window.get()));
		EXPECT_EQ(window->getFocusTarget(), c);
	}
}
