#include "pch.h"

/**/

#include "BindingFixture.hpp"
#include "RouterFixture.hpp"
#include "TestWindowManager.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif

namespace hg::test {
	using namespace engine::reflow;
	using namespace std::chrono_literals;

	namespace {
		struct Entry {
			u32 id = 0u;
			String text {};

			[[nodiscard]] bool operator==(ref<const Entry>) const = default;
		};

		constexpr auto entryKey = [](ref<const Entry> entry_) { return entry_.id; };

		class BlurProbe :
			public uikit::InputText {
		public:
			using uikit::InputText::InputText;

		public:
			u32 blurs = 0u;

		public:
			EventReply invokeOnBlur(ref<const FocusEvent> event_) override {
				++blurs;
				return uikit::InputText::invokeOnBlur(event_);
			}
		};
	}

	class ListSource :
		public Binding {
	public:
		Vector<Entry> list { Entry { 1u, "a" }, Entry { 2u, "b" }, Entry { 3u, "c" } };
		u32 reads = 0u;
		u32 made = 0u;

	public:
		[[nodiscard]] auto source() {
			return listOf(
				poll(
					[this]() -> ref<const Vector<Entry>> {
						++reads;
						return list;
					},
					PollRate::eFrame
				),
				entryKey
			);
		}

		void bindRows() {
			uikit::bindChildren(
				*panel,
				source(),
				[this](ref<const u32>, ref<const sptr<Signal<Entry>>> entry_) -> sptr<Widget> {
					++made;
					auto text = make_sptr<uikit::Text>();
					bindSlot<attr::TextData::text>(*text, entry_->source() | map([](ref<const Entry> e_) { return e_.text; }));
					return text;
				}
			);
		}

		[[nodiscard]] sptr<Widget> child(const size_t index_) const {
			return (*panel->children())[index_];
		}

		[[nodiscard]] String textOf(const size_t index_) const {
			return std::static_pointer_cast<uikit::Text>(child(index_))->get<attr::TextData::text>();
		}
	};

	/**
	 * Rows with an input each, its commits counted per key.
	 */
	class ListSourceEdits :
		public ListSource {
	public:
		using Input = decltype(uikit::makeInputFloat());

	public:
		Vector<Input> inputs;
		Vector<u32> commits = Vector<u32>(4u, 0u);
		std::function<void()> onSecond = [] {};

	public:
		void SetUp() override {
			ListSource::SetUp();
			TestWindowManager::install(window);
		}

		void TearDown() override {
			TestWindowManager::uninstall(window);
			ListSource::TearDown();
		}

		void bindInputs() {
			uikit::bindChildren(
				*panel,
				source(),
				[this](ref<const u32> key_, ref<const sptr<Signal<Entry>>>) -> sptr<Widget> {
					auto input = uikit::makeInputFloat();
					::hg::discard = input->onInputChange([this, key = key_](ref<const InputChangeEvent>) {
						++commits[key];
						if (key == 2u) {
							onSecond();
						}
						return EventResponse::eConsumed;
					});
					inputs.push_back(input);
					return input;
				}
			);
			run();
		}
	};

	class ForEach :
		public ListSource {};

	TEST_F(ForEach, RowsSitBetweenFixedRows) {
		panel->set<attr::FlexLayout::rowGap>(0.F);
		const auto head = mounted();
		const auto rows = uikit::makeForEach(
			source(),
			[](ref<const u32>, ref<const sptr<Signal<Entry>>>) -> sptr<Widget> {
				auto text = make_sptr<uikit::Text>();
				text->setText("row");
				return text;
			}
		);
		panel->addChild(rows);
		const auto tail = mounted();
		head->setText("head");
		tail->setText("tail");
		run();
		tick(window);

		ASSERT_EQ(rows->children()->size(), 3uz);
		const auto& first = (*rows->children())[0]->getLayoutState();
		const auto& second = (*rows->children())[1]->getLayoutState();
		EXPECT_EQ(second.layoutOffset.y, first.layoutOffset.y + first.layoutSize.y);
		EXPECT_EQ(first.layoutOffset.y, head->getLayoutState().layoutOffset.y + head->getLayoutState().layoutSize.y);
		EXPECT_EQ(tail->getLayoutState().layoutOffset.y, first.layoutOffset.y + 3.F * first.layoutSize.y);
	}

	TEST_F(ForEach, EmptyListTakesNoGap) {
		panel->set<attr::FlexLayout::rowGap>(8.F);
		list.clear();
		const auto head = mounted();
		panel->addChild(
			uikit::makeForEach(
				source(),
				[](ref<const u32>, ref<const sptr<Signal<Entry>>>) -> sptr<Widget> { return make_sptr<uikit::Text>(); }
			)
		);
		const auto tail = mounted();
		head->setText("head");
		tail->setText("tail");
		run();
		tick(window);

		const auto& top = head->getLayoutState();
		EXPECT_EQ(tail->getLayoutState().layoutOffset.y, top.layoutOffset.y + top.layoutSize.y + 8.F);
	}

	TEST_F(ListSourceEdits, RemovedRowSettlesItsEdit) {
		bindInputs();
		inputs[1]->focus();
		inputs[1]->setEditText("2");

		list.erase(list.begin() + 1);
		run();

		EXPECT_EQ(commits[2], 1u);
		EXPECT_EQ(inputs[1]->value(), 2.);
		EXPECT_EQ(inputs[1]->parent(), nullptr);
		EXPECT_EQ(window->getFocusTarget(), window);
		EXPECT_EQ(panel->children()->size(), 2uz);
	}

	TEST_F(ListSourceEdits, ABlurDuringTheReleaseKeepsTheRowItBringsBack) {
		auto log = Vector<string> {};
		auto rows = Vector<sptr<ReflowModule::ProbeWidget<>>> {};
		uikit::bindChildren(
			*panel,
			source(),
			[this, &log, &rows](ref<const u32>, ref<const sptr<Signal<Entry>>>) -> sptr<Widget> {
				++made;
				auto row = make_sptr<ReflowModule::ProbeWidget<>>("row", &log);
				row->focusable = true;
				rows.push_back(row);
				return row;
			}
		);
		run();
		WindowManager::get()->focus(window, rows[1]);
		rows[1]->blurHook = [this] { list.insert(list.begin() + 1, Entry { 2u, "b" }); };

		list.erase(list.begin() + 1);
		run();
		run();

		EXPECT_EQ(rows[1]->parent(), panel);
		EXPECT_EQ(made, 3u);
		EXPECT_EQ(panel->children()->size(), 3uz);
	}

	TEST_F(ListSourceEdits, ListenerRemovesAFurtherRow) {
		bindInputs();
		onSecond = [this] { std::erase_if(list, [](ref<const Entry> e_) { return e_.id == 3u; }); };
		inputs[1]->setEditText("2");
		inputs[2]->setEditText("3");

		list.erase(list.begin() + 1);
		run();
		run();

		EXPECT_EQ(commits[2], 1u);
		EXPECT_EQ(commits[3], 1u);
		EXPECT_EQ(inputs[2]->value(), 3.);
		ASSERT_EQ(panel->children()->size(), 1uz);
		EXPECT_EQ(child(0u), inputs[0]);
	}

	TEST_F(ListSourceEdits, ListenerDropsTheHost) {
		bindInputs();
		onSecond = [this] { window->setContent(make_sptr<uikit::VerticalLayout>()); };
		inputs[1]->setEditText("2");

		list.erase(list.begin() + 1);
		run();
		run();

		EXPECT_EQ(commits[2], 1u);
		EXPECT_EQ(panel->children()->size(), 3uz);
	}

	TEST_F(ListSource, VersionChangesOnlyWithContent) {
		const auto keyed = source();
		keyed->refresh();
		auto version = keyed->version();
		EXPECT_EQ(keyed->count(), 3u);
		EXPECT_EQ(keyed->key(1u), 2u);
		EXPECT_EQ(keyed->item(1u).text, "b");

		keyed->refresh();
		EXPECT_EQ(keyed->version(), version);

		const auto expectNewVersion = [&keyed, &version] {
			keyed->refresh();
			EXPECT_NE(keyed->version(), version);
			version = keyed->version();
		};

		list[0].text = "changed";
		expectNewVersion();
		std::swap(list[0], list[1]);
		expectNewVersion();
		list.pop_back();
		expectNewVersion();
	}

	TEST_F(ListSource, RowsAreMadeOncePerKey) {
		bindRows();
		run();
		const auto first = child(0u);
		const auto third = child(2u);

		list = { Entry { 3u, "c" }, Entry { 1u, "a" }, Entry { 4u, "d" } };
		run();
		run();

		EXPECT_EQ(made, 4u);
		ASSERT_EQ(panel->children()->size(), 3uLL);
		EXPECT_EQ(child(0u), third);
		EXPECT_EQ(child(1u), first);
		EXPECT_EQ(textOf(2u), "d");
	}

	TEST_F(ListSource, KeptRowGetsItsNewItem) {
		bindRows();
		run();
		run();
		const auto row = child(1u);
		ASSERT_EQ(textOf(1u), "b");

		list[1].text = "new";
		run();
		run();

		EXPECT_EQ(child(1u), row);
		EXPECT_EQ(textOf(1u), "new");
	}

	TEST_F(ListSource, OrderAndItemChangeInOneRefresh) {
		bindRows();
		run();
		run();
		const auto first = child(0u);
		const auto second = child(1u);

		list = { Entry { 2u, "new" }, Entry { 1u, "a" }, Entry { 3u, "c" } };
		run();
		run();

		EXPECT_EQ(made, 3u);
		EXPECT_EQ(child(0u), second);
		EXPECT_EQ(child(1u), first);
		EXPECT_EQ(textOf(0u), "new");
		EXPECT_EQ(textOf(1u), "a");
	}

	TEST_F(ListSource, HostsSharingOneSourceBothFollowIt) {
		const auto root = make_sptr<uikit::VerticalLayout>();
		const auto other = make_sptr<uikit::VerticalLayout>();
		window->setContent(root);
		root->addChild(panel);
		root->addChild(other);

		const auto keyed = source();
		const auto make = [](ref<const u32>, ref<const sptr<Signal<Entry>>>) -> sptr<Widget> { return make_sptr<uikit::Text>(); };
		uikit::bindChildren(*panel, keyed, make);
		uikit::bindChildren(*other, keyed, make);
		run();
		ASSERT_EQ(panel->children()->size(), 3uLL);
		ASSERT_EQ(other->children()->size(), 3uLL);
		EXPECT_NE((*panel->children())[0], (*other->children())[0]);

		list.pop_back();
		run();
		EXPECT_EQ(panel->children()->size(), 2uLL);
		EXPECT_EQ(other->children()->size(), 2uLL);
	}

	TEST_F(ListSource, HostUnmountedWhileMakingAppliesAfterRemount) {
		const auto elsewhere = make_sptr<uikit::VerticalLayout>();
		uikit::bindChildren(
			*panel,
			source(),
			[this, &elsewhere](ref<const u32> key_, ref<const sptr<Signal<Entry>>>) -> sptr<Widget> {
				++made;
				if (key_ == 4u) {
					window->setContent(elsewhere);
				}
				return make_sptr<uikit::Text>();
			}
		);
		run();
		const auto first = child(0u);
		const auto third = child(2u);

		list = { Entry { 3u, "c" }, Entry { 4u, "d" }, Entry { 1u, "a" } };
		run();
		ASSERT_EQ(made, 4u);

		window->setContent(panel);
		run();

		EXPECT_EQ(made, 4u);
		ASSERT_EQ(panel->children()->size(), 3uLL);
		EXPECT_EQ(child(0u), third);
		EXPECT_EQ(child(2u), first);
	}

	TEST_F(ListSource, KeptRowKeepsFocusAndPopup) {
		auto inputs = Vector<sptr<BlurProbe>> {};
		auto polls = Vector<u32>(4u, 0u);
		uikit::bindChildren(
			*panel,
			source(),
			[&inputs, &polls](ref<const u32> key_, ref<const sptr<Signal<Entry>>>) -> sptr<Widget> {
				const auto content = make_sptr<uikit::Stack>(ReflowClassList {});
				auto text = make_sptr<uikit::Text>();
				/* A remount attaches the binding again, which reads at once instead of a second later. */
				bindSlot<attr::TextData::text>(*text, poll([&polls, key = key_]() -> String { ++polls[key]; return {}; }, PollRate::eHz1));
				content->addChild(text);
				auto input = make_sptr<BlurProbe>(clone(content), std::move(text), "");
				content->setParent(input);
				inputs.push_back(input);
				return input;
			}
		);
		run();
		run(1ms);
		ASSERT_EQ(inputs.size(), 3uLL);
		const auto once = Vector<u32> { 0u, 1u, 1u, 1u };
		ASSERT_EQ(polls, once);

		auto router = EventRouter {};
		router.registerWindow(window);
		router.focus(window, inputs[1]);
		ASSERT_EQ(window->getFocusTarget(), inputs[1]);

		list = { list[1], list[0], list[2] };
		run(1ms);
		run(1ms);

		EXPECT_EQ(polls, once);
		EXPECT_EQ(child(0u), inputs[1]);
		EXPECT_EQ(window->getFocusTarget(), inputs[1]);
		EXPECT_TRUE(inputs[1]->state().isFocus());
		EXPECT_EQ(inputs[1]->getBindingScheduler(), &scheduler);
		EXPECT_EQ(inputs[1]->blurs, 0u);

		auto closed = false;
		const auto popup = router.openPopup(window, make_sptr<uikit::Text>(), PopupAnchor {}, inputs[1], None, [&closed]() { closed = true; });

		list = { list[1], list[0], list[2] };
		run(1ms);
		run(1ms);
		EXPECT_EQ(polls, once);
		/* Any routed event drops the popups whose anchor unmounted. */
		discard = router.route(window, engine::input::event::MouseMoveEvent { math::fvec2 { 300.F, 200.F }, math::fvec2 { 0.F }, 0u, 0u });

		EXPECT_EQ(child(1u), inputs[1]);
		EXPECT_FALSE(closed);
		EXPECT_TRUE(router.hasOpenPopup(window.get()));

		/* The popup took the focus, which goes back to the moved row. */
		router.closePopup(popup);
		EXPECT_EQ(window->getFocusTarget(), inputs[1]);

		router.unregisterWindow(window.get());
	}

	TEST_F(ListSource, RemovedRowLeavesTheScheduler) {
		auto polls = Vector<u32>(4u, 0u);
		uikit::bindChildren(
			*panel,
			source(),
			[&polls](ref<const u32> key_, ref<const sptr<Signal<Entry>>>) -> sptr<Widget> {
				auto text = make_sptr<uikit::Text>();
				bindSlot<attr::TextData::text>(*text, poll([&polls, key = key_]() -> String { ++polls[key]; return {}; }, PollRate::eFrame));
				return text;
			}
		);
		run();
		run();
		const auto removed = child(1u);
		ASSERT_EQ(polls[2], 1u);

		list.erase(list.begin() + 1);
		run();
		const auto before = polls[2];
		run();
		run();

		EXPECT_EQ(removed->parent(), nullptr);
		EXPECT_EQ(polls[2], before);
		EXPECT_GT(polls[1], 1u);
	}

	TEST_F(ListSource, HiddenListDoesNotRefresh) {
		bindRows();
		run();

		panel->state().unset(WidgetStateFlagBits::eVisible);
		const auto before = reads;
		run();
		run();
		EXPECT_EQ(reads, before);

		panel->state().set(WidgetStateFlagBits::eVisible);
		run();
		EXPECT_EQ(reads, before + 1u);
	}

	TEST_F(ListSource, NoValueEmptiesTheList) {
		auto present = true;
		uikit::bindChildren(
			*panel,
			listOf(
				poll(
					[this, &present]() -> Opt<Vector<Entry>> {
						if (not present) {
							return None;
						}

						return list;
					},
					PollRate::eFrame
				),
				entryKey
			),
			[](ref<const u32>, ref<const sptr<Signal<Entry>>>) -> sptr<Widget> { return make_sptr<uikit::Text>(); }
		);
		run();
		ASSERT_EQ(panel->children()->size(), 3uLL);

		present = false;
		run();
		EXPECT_TRUE(panel->children()->empty());

		present = true;
		run();
		EXPECT_EQ(panel->children()->size(), 3uLL);
	}

	TEST_F(ListSource, SteadyListDoesNotMarkLayout) {
		bindRows();
		run();
		run();

		::hg::discard = panel->clearLayoutPending();
		run();
		EXPECT_FALSE(panel->state().isLayoutPending());
	}

	TEST_F(ListSource, SteadyListAllocatesNothing) {
		const auto allocations = []() -> u64 {
			#if defined(HG_ALLOC_GATE)
			return ::hg::engine::memory::gate::thisThread().totalAllocs;
			#else
			return 0u;
			#endif
		};

		bindRows();
		for (auto i = 0u; i < 120u; ++i) {
			/* Both lengths once, so every buffer has its capacity before counting. */
			list[1].text = (i & 1u) == 0u ? "x" : "y";
			run();
		}

		const auto before = allocations();
		for (auto i = 0u; i < 600u; ++i) {
			run();
		}
		for (auto i = 0u; i < 600u; ++i) {
			list[1].text = (i & 1u) == 0u ? "x" : "y";
			run();
		}
		EXPECT_EQ(allocations() - before, 0u);

		#if not defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "allocations are only counted with HELIOGRIM_ALLOC_GATE";
		#endif
	}
}
