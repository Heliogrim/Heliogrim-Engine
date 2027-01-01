#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Atom/Text.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/InputSegment.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/SegmentGroup.hpp>

#include "RouterFixture.hpp"
#include "SegmentMarks.hpp"
#include "WidgetTestKit.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace ReflowModule {
	namespace {
		[[nodiscard]] sptr<SegmentGroup> mountGroup(ref<RouterFixture> fixture_, const u32 count_, const u32 selected_ = 0u) {
			auto labels = Vector<String> {};
			for (auto index = 0u; index < count_; ++index) {
				labels.emplace_back(std::format("Item {}", index));
			}

			auto group = makeSegmentGroup(::hg::move(labels), selected_);
			RouterFixture::size(group, 100.F);
			fixture_.a->clearChildren();
			fixture_.a->addChild(group);
			fixture_.tick(fixture_.window);
			fixture_.router.focus(fixture_.window, group);
			return group;
		}
	}

	TEST_F(RouterFixture, OneTabStopForTheGroup) {
		const auto before = make_sptr<Leaf>("before", &log);
		before->focusable = true;
		size(before, 20.F);
		const auto group = makeSegmentGroup(Vector<String> { "A", "B", "C" });
		size(group, 100.F);
		const auto after = make_sptr<Leaf>("after", &log);
		after->focusable = true;
		size(after, 20.F);

		a->clearChildren();
		a->addChild(before);
		a->addChild(group);
		a->addChild(after);
		auto scope = make_sptr<FocusScope>(FocusScopeKind::ePanel);
		mount(scope);
		scope->setContent(a);
		tick(window);

		router.focus(window, before);
		key('\t');
		EXPECT_EQ(window->getFocusTarget(), group);
		key('\t');
		EXPECT_EQ(window->getFocusTarget(), after);
	}

	TEST_F(RouterFixture, LeftRightMoveAndApply) {
		auto group = mountGroup(*this, 3u, 1u);
		auto changes = Vector<u32> {};
		group->onChange = [&changes](const u32 index_) { changes.emplace_back(index_); };

		EXPECT_TRUE(key(::hg::engine::input::key::right).isConsumed());
		EXPECT_EQ(group->selected().value(), 2u);
		EXPECT_TRUE(key(::hg::engine::input::key::left).isConsumed());
		EXPECT_TRUE(key(::hg::engine::input::key::left).isConsumed());
		EXPECT_EQ(group->selected().value(), 0u);
		EXPECT_EQ(changes, (Vector<u32> { 2u, 1u, 0u }));
	}

	TEST_F(RouterFixture, StaysPutAtTheEnds) {
		auto group = mountGroup(*this, 2u);
		auto changes = 0u;
		group->onChange = [&changes](u32) { ++changes; };

		EXPECT_TRUE(key(::hg::engine::input::key::left).isConsumed());
		EXPECT_EQ(group->selected().value(), 0u);

		EXPECT_TRUE(key(::hg::engine::input::key::right).isConsumed());
		EXPECT_TRUE(key(::hg::engine::input::key::right).isConsumed());
		EXPECT_EQ(group->selected().value(), 1u);
		EXPECT_EQ(changes, 1u);
	}

	TEST_F(RouterFixture, ClickSelectsItem) {
		auto labels = Vector<String> { "A", "B", "C" };
		auto group = makeSegmentGroup(::hg::move(labels));
		size(group, 100.F);
		auto picked = Vector<u32> {};
		group->onChange = [&picked](const u32 index_) { picked.emplace_back(index_); };
		a->clearChildren();
		a->addChild(group);
		tick(window);

		const auto& row = *group->children();
		ASSERT_EQ(row.size(), 2uz);
		const auto& items = *row[1]->children();
		const auto& target = items[5]->getLayoutState();
		mouse(
			static_cast<s32>(target.layoutOffset.x + 2.F),
			static_cast<s32>(target.layoutOffset.y + 2.F),
			true,
			::hg::engine::input::mouse::left
		);

		EXPECT_EQ(group->selected().value(), 2u);
		EXPECT_EQ(picked, (Vector<u32> { 2u }));
		EXPECT_TRUE(items[5]->styleStates().unwrap & static_cast<u8>(InteractiveStateFlagBits::eSelected));
		EXPECT_FALSE(items[1]->styleStates().unwrap & static_cast<u8>(InteractiveStateFlagBits::eSelected));
	}

}

namespace hg::test {
	class SegmentGroup :
		public ::ReflowModule::RouterFixture {};

	TEST_F(SegmentGroup, SelectFromCodeIsSilent) {
		auto group = ::ReflowModule::mountGroup(*this, 3u);
		auto changes = 0u;
		group->onChange = [&changes](u32) { ++changes; };

		group->select(Some(2u));

		EXPECT_EQ(group->selected().value(), 2u);
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(SegmentGroup, NoSelection) {
		auto group = ::ReflowModule::mountGroup(*this, 3u);
		auto picked = Vector<u32> {};
		group->onChange = [&picked](u32 index_) { picked.emplace_back(index_); };

		group->select(None);
		EXPECT_FALSE(group->selected().has_value());

		group->select(Some(3u));
		EXPECT_FALSE(group->selected().has_value());

		key(::hg::engine::input::key::right);
		EXPECT_EQ(group->selected().value(), 0u);

		group->select(None);
		key(::hg::engine::input::key::left);
		EXPECT_EQ(group->selected().value(), 2u);

		EXPECT_EQ(picked, (Vector<u32> { 0u, 2u }));
	}

	TEST_F(SegmentGroup, MarksLineEveryMarkedItemAndSelectNothing) {
		auto group = ::ReflowModule::mountGroup(*this, 3u, 1u);
		group->select(None);

		group->mark(Vector<u32> { 0u, 2u, 7u });

		EXPECT_EQ(marksOf(group), (Vector<u32> { 0u, 2u }));
		EXPECT_FALSE(group->selected().has_value());

		group->mark(Vector<u32> {});

		EXPECT_EQ(marksOf(group), (Vector<u32> {}));
	}

	TEST_F(SegmentGroup, SelectingAValueClearsTheMarks) {
		auto group = ::ReflowModule::mountGroup(*this, 3u, 1u);
		group->mark(Vector<u32> { 0u });
		ASSERT_EQ(marksOf(group), (Vector<u32> { 0u }));

		group->select(Some(u32 { 1u }));

		EXPECT_EQ(marksOf(group), (Vector<u32> {}));

		group->mark(Vector<u32> { 0u });
		ASSERT_EQ(marksOf(group), (Vector<u32> { 0u }));
		group->select(Some(u32 { 2u }));

		EXPECT_EQ(marksOf(group), (Vector<u32> {}));
	}

	TEST_F(SegmentGroup, KeysOnMarkedItemsPickAnEndAndClearTheMarks) {
		auto group = ::ReflowModule::mountGroup(*this, 3u, 1u);
		auto changes = Vector<u32> {};
		group->onChange = [&changes](const u32 index_) { changes.emplace_back(index_); };

		for (const auto pressed : { ::hg::engine::input::key::left, ::hg::engine::input::key::right }) {
			group->select(None);
			group->mark(Vector<u32> { 0u, 1u });
			ASSERT_EQ(marksOf(group), (Vector<u32> { 0u, 1u }));

			EXPECT_TRUE(key(pressed).isConsumed());

			EXPECT_EQ(marksOf(group), (Vector<u32> {}));
		}

		EXPECT_EQ(changes, (Vector<u32> { 2u, 0u }));
	}

	TEST_F(SegmentGroup, OnlyTheSelectedItemIsAHit) {
		const auto group = makeSegmentGroup(Vector<String> { "Static", "Dynamic" }, 1u);
		const auto texts = allOf<Text>(group);
		ASSERT_EQ(texts.size(), 2uz);

		EXPECT_FALSE(group->highlight("static"));

		group->select(Some(0u));

		EXPECT_TRUE(group->highlight("static"));
		EXPECT_EQ(texts[0]->highlighted(), "static");
		EXPECT_TRUE(texts[1]->highlighted().empty());
	}

	TEST_F(SegmentGroup, NothingSelectedIsNoHit) {
		const auto group = makeSegmentGroup(Vector<String> { "Static", "Dynamic" });
		const auto texts = allOf<Text>(group);
		ASSERT_TRUE(group->highlight("static"));

		group->select(None);

		EXPECT_FALSE(group->highlight("static"));
		EXPECT_TRUE(texts[0]->highlighted().empty());

		// A mixed input selects nothing either
		const auto input = makeInputSegment(Vector<String> { "Static", "Dynamic" });
		input->setValue(0u);
		ASSERT_TRUE(input->highlightValue("static"));

		input->setMixedValues(Vector<u32> { 0u, 1u });

		EXPECT_FALSE(input->highlightValue("static"));
	}
}
