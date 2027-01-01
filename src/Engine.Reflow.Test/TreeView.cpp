#include "pch.h"

/**/

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg;
using namespace hg::engine::reflow;
using namespace ReflowModule;

namespace hg::test {
	namespace key = ::hg::engine::input::key;
	namespace mouse_button = ::hg::engine::input::mouse;

	using Tree = engine::reflow::TreeView<s32, std::type_identity_t>;

	namespace {
		constexpr float rowHeight = 20.F;

		// Items 1 to roots_, with `nested_` the item 1 holds 101 which holds 201
		[[nodiscard]] sptr<Tree> makeTree(const s32 roots_, const bool nested_, const ptr<Vector<string>> log_) {
			auto tree = make_sptr<Tree>();
			tree->_resolveChildren = [nested_](ref<const s32> item_, ref<Vector<s32>> children_) {
				if (nested_ && (item_ == 1 || item_ == 101)) {
					children_.emplace_back(item_ + 100);
				}
			};
			tree->_generateFromData = [log_](ref<const s32>) -> sptr<Widget> {
				auto content = make_sptr<RouterFixture::Leaf>("row", log_);
				RouterFixture::size(content, rowHeight);
				return content;
			};

			Vector<s32> roots {};
			for (s32 item = 1; item <= roots_; ++item) {
				roots.emplace_back(item);
			}
			tree->setTreeViewSource(roots);
			return tree;
		}

		[[nodiscard]] math::ivec2 centerOf(ref<const sptr<Widget>> widget_) {
			const auto& layout = widget_->getLayoutState();
			return math::ivec2 {
				static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x / 2.F),
				static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y / 2.F)
			};
		}
	}

	class TreeView :
		public RouterFixture {
	public:
		sptr<Tree> tree;

	public:
		void show(const s32 roots_, const bool nested_ = false, const float height_ = 200.F) {
			tree = makeTree(roots_, nested_, &log);
			size(tree, height_);
			mount(tree);
			tick(window);
		}

		[[nodiscard]] sptr<Widget> row(const u64 index_) const {
			return (*tree->children())[index_];
		}

		void press(const u64 index_) {
			const auto at = centerOf(row(index_));
			mouse(at.x, at.y, true, mouse_button::left);
			mouse(at.x, at.y, false, mouse_button::left);
		}
	};

	TEST_F(TreeView, PressOnTheSelectedRowActivates) {
		show(3);
		Vector<s32> activated {};
		tree->onActivate = [&activated](ref<const s32> item_) { activated.emplace_back(item_); };

		press(1);
		press(1);

		EXPECT_EQ(activated, (Vector<s32> { 2, 2 }));
	}

	TEST_F(TreeView, ArrowsDoNotActivate) {
		show(3);
		s32 activated = 0;
		tree->onActivate = [&activated](ref<const s32>) { ++activated; };
		press(0);

		key(key::down);
		key(key::down);
		key(key::up);

		EXPECT_EQ(activated, 1);
		ASSERT_TRUE(tree->cursor() != None);
		EXPECT_EQ(*tree->cursor(), 2);
	}

	TEST_F(TreeView, ExpandAllShowsEveryLevel) {
		show(1, true);
		ASSERT_EQ(tree->children()->size(), 1);

		tree->expandAll();
		tick(window);

		EXPECT_EQ(tree->children()->size(), 3);
		EXPECT_TRUE(tree->isOpen(101));
	}

	TEST_F(TreeView, ToggleFolds) {
		show(1, true);
		EXPECT_FALSE(tree->isOpen(1));

		tree->toggle(1);
		tick(window);
		EXPECT_TRUE(tree->isOpen(1));
		EXPECT_EQ(tree->children()->size(), 2);

		tree->toggle(1);
		tick(window);
		EXPECT_FALSE(tree->isOpen(1));
		EXPECT_EQ(tree->children()->size(), 1);
	}

	TEST_F(TreeView, CursorScrollsIntoView) {
		show(10, false, 60.F);
		bool selected = false;
		tree->_selectedFnc = [&selected](ref<const Tree::selected_set_type> selection_) {
			selected = selection_.contains(10);
		};

		tree->setCursor(10);
		tick(window);
		tick(window);

		const auto& view = tree->getLayoutState();
		const auto& last = row(9)->getLayoutState();
		EXPECT_TRUE(selected);
		ASSERT_TRUE(tree->cursor() != None);
		EXPECT_EQ(*tree->cursor(), 10);
		EXPECT_GE(last.layoutOffset.y, view.layoutOffset.y);
		EXPECT_LE(last.layoutOffset.y + last.layoutSize.y, view.layoutOffset.y + view.layoutSize.y);
	}

	TEST_F(TreeView, CursorFindsARowWhichWasJustExpanded) {
		show(1, true);

		tree->expandAll();
		tree->setCursor(201);

		ASSERT_TRUE(tree->cursor() != None);
		EXPECT_EQ(*tree->cursor(), 201);
	}

	TEST_F(TreeView, CursorScrollsToAnExpandedRowWithinOneTick) {
		show(10, true, 60.F);

		tree->expandAll();
		tree->setCursor(10);
		tick(window);

		ASSERT_EQ(tree->children()->size(), 12);
		const auto& view = tree->getLayoutState();
		const auto& last = row(11)->getLayoutState();
		EXPECT_GE(last.layoutOffset.y, view.layoutOffset.y);
		EXPECT_LE(last.layoutOffset.y + last.layoutSize.y, view.layoutOffset.y + view.layoutSize.y);
	}

	TEST_F(TreeView, ToggleSeesAPendingRefresh) {
		show(1, true);

		tree->expandAll();
		EXPECT_TRUE(tree->isOpen(1));
		tree->toggle(1);

		EXPECT_FALSE(tree->isOpen(1));
		tick(window);
		EXPECT_EQ(tree->children()->size(), 1);
	}

	TEST_F(TreeView, WorksAwayFromTheOrigin) {
		window->setClientSize(math::vec2 { 800.F, 600.F });
		ctx.localOffset = math::vec2 { 300.F, 200.F };
		ctx.localSize = math::vec2 { 800.F, 600.F };
		show(3);
		ASSERT_GE(row(1)->getLayoutState().layoutOffset.x, 300.F);
		ASSERT_GE(row(1)->getLayoutState().layoutOffset.y, 200.F);

		press(1);

		ASSERT_TRUE(tree->cursor() != None);
		EXPECT_EQ(*tree->cursor(), 2);
	}

	TEST_F(TreeView, RowsTakeFocusByDefault) {
		show(3);
		press(1);
		EXPECT_TRUE(row(1)->isFocusable());
		EXPECT_EQ(window->getFocusTarget(), row(1));
		ASSERT_TRUE(tree->cursor() != None);
		EXPECT_EQ(*tree->cursor(), 2);

		tree->rowsTakeFocus = false;
		tree->setTreeViewSource(Vector<s32> { 1, 2, 3 });
		tick(window);
		press(2);

		EXPECT_FALSE(row(2)->isFocusable());
		EXPECT_NE(window->getFocusTarget(), row(2));
		ASSERT_TRUE(tree->cursor() != None);
		EXPECT_EQ(*tree->cursor(), 3);
	}

	TEST_F(TreeView, ActivateListenerMayDropTheTree) {
		show(3);
		const auto raw = tree.get();
		const auto at = centerOf(row(0));
		s32 activated = 0;
		raw->onActivate = [this, &activated](ref<const s32>) {
			window->setContent(a);
			tree.reset();
			++activated;
		};

		raw->invokeOnMouseButtonDown(MouseEvent { at, mouse_button::left, true, 0u });

		EXPECT_EQ(activated, 1);
		EXPECT_FALSE(tree);
	}

	TEST_F(TreeView, CursorLeavesARowWithoutWidgetAlone) {
		show(3);
		tree->_generateFromData = [generate = tree->_generateFromData](ref<const s32> item_) -> sptr<Widget> {
			return item_ == 2 ? nullptr : generate(item_);
		};
		tree->setTreeViewSource(Vector<s32> { 1, 2, 3 });
		tick(window);
		tree->setCursor(1);
		auto selections = 0u;
		tree->_selectedFnc = [&selections](const auto&) { ++selections; };

		tree->setCursor(2);

		ASSERT_TRUE(tree->cursor() != None);
		EXPECT_EQ(*tree->cursor(), 1);
		EXPECT_EQ(selections, 0u);
	}

	TEST_F(TreeView, ToggleIgnoresAnItemInAFoldedParent) {
		show(1, true);
		tree->expandAll();
		tick(window);
		tree->toggle(1);
		tick(window);
		ASSERT_EQ(tree->children()->size(), 1);

		tree->toggle(101);
		tick(window);

		EXPECT_TRUE(tree->isOpen(101));
		EXPECT_EQ(tree->children()->size(), 1);
	}
}
