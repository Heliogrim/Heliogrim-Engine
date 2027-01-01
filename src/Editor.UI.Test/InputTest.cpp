#include "pch.h"

/**/

#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Engine.Common/__macro.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>

import Editor.UI;
import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace ReflowModule {
	class LayoutingBoxFixture :
		public testing::Test {
	public:
		constexpr static auto default_test_offset = math::vec2 { 0.f };
		constexpr static auto default_test_dimension = math::vec2 { 320.f, 240.f };
		constexpr static auto default_test_scale = 1.f;

	protected:
		engine::reflow::LayoutContext _reflowContext;
		engine::reflow::ReflowState _reflowState;
		SharedPtr<engine::reflow::uikit::BoxLayout> _box;

	public:
		void attach(auto&& widget_) {
			_box->setChild(::hg::forward<decltype(widget_)>(widget_));
		}

		void computeLayout() {
			engine::reflow::ReflowEngine::tick(_reflowState, _box, clone(_reflowContext));
		}

	public:
		void SetUp() override {
			_box = make_sptr<engine::reflow::uikit::BoxLayout>();
			_reflowState = engine::reflow::ReflowState {};
			_reflowContext = engine::reflow::LayoutContext { default_test_offset, default_test_dimension, default_test_scale };

			_box->getLayoutAttributes().update<engine::reflow::attr::BoxLayout::placement>(engine::reflow::ReflowPlacement::eTopLeft);

			auto& layout = _box->getLayoutState();
			layout.layoutOffset = default_test_offset;
			layout.layoutSize = default_test_dimension;
			layout.computeSize = default_test_dimension;
			layout.prefetchMaxSize = default_test_dimension;
			layout.prefetchMinSize = default_test_dimension;
			layout.prefetchSize = default_test_dimension;
			layout.referenceSize = default_test_dimension;
		}

		void TearDown() override {
			ASSERT_EQ(_box.use_count(), 1);

			_reflowState.reset();
			_box.reset();
		}
	};

	template <typename WidgetType_>
	constexpr static auto generic_test_empty_input(
		ref<LayoutingBoxFixture> self_,
		auto&& factoryFn_,
		const math::vec2 expectedSize_ = math::vec2 { 0.f }
	) {

		auto subject = factoryFn_();
		self_.attach(subject);

		self_.computeLayout();

		const auto& layout = subject->getLayoutState();
		EXPECT_TRUE(layout.layoutOffset.allZero());
		EXPECT_EQ(layout.layoutSize, expectedSize_);
	}

	TEST(InputAssetField, ContentFitsOneTextLine) {
		const auto field = editor::ui::InputAsset::makeField();
		const auto& attr = field->getContent()->getLayoutAttributes();
		const auto& padding = attr.valueOf<attr::BoxLayout::padding>();

		// 20: the one-line box of fieldText, pinned by InputText.EmptyFieldKeepsOneLineBoxHeight
		EXPECT_GE(attr.valueOf<attr::BoxLayout::minHeight>().value - padding.y - padding.w, 20.F);
		EXPECT_EQ(attr.valueOf<attr::BoxLayout::maxHeight>().value, attr.valueOf<attr::BoxLayout::minHeight>().value);
	}

	TEST_F(LayoutingBoxFixture, EmptyUikitInputAsset) {
		GTEST_SKIP() << "Currently unsupported stub for asset inputs."sv;
		generic_test_empty_input<editor::ui::InputAsset>(*this, []() { return make_sptr<editor::ui::InputAsset>(); });
	}

	TEST(InputSelect, InputSelectShowsBoundValue) {
		const auto content = make_sptr<uikit::Stack>();
		const auto text = make_sptr<uikit::Text>();
		const auto select = make_sptr<editor::ui::InputSelect>(clone(content), clone(text));
		content->setParent(select);
		content->addChild(clone(text));

		BindingScheduler scheduler;
		const auto window = make_sptr<Window>();
		window->setBindingScheduler(&scheduler);
		window->setClientSize(math::vec2 { 320.F, 240.F });
		window->setContent(select);

		ReflowState state;
		const LayoutContext context { math::vec2 { 0.F }, math::vec2 { 320.F, 240.F }, 1.F };
		ReflowEngine::tick(state, window, clone(context));

		EventRouter router;
		router.registerWindow(window);
		router.focus(window, select);
		ASSERT_TRUE(select->state().isFocus());

		Signal<String> signal { String { "Second" } };
		bindSlot<attr::InputData::value>(*select, signal.source());
		::hg::discard = scheduler.tick(std::chrono::steady_clock::now());
		ReflowEngine::tick(state, window, clone(context));

		EXPECT_EQ(text->getText(), "Second");

		router.unregisterWindow(window.get());
		window->setContent(NullWidget::instance());
	}

	TEST(InputSelect, IsEmptyWhileMissing) {
		const auto content = make_sptr<uikit::Stack>();
		const auto text = make_sptr<uikit::Text>();
		const auto select = make_sptr<editor::ui::InputSelect>(clone(content), clone(text));
		content->setParent(select);
		content->addChild(clone(text));

		BindingScheduler scheduler;
		const auto window = make_sptr<Window>();
		window->setBindingScheduler(&scheduler);
		window->setClientSize(math::vec2 { 320.F, 240.F });
		window->setContent(select);

		ReflowState state;
		const LayoutContext context { math::vec2 { 0.F }, math::vec2 { 320.F, 240.F }, 1.F };
		Opt<String> source = Some(String { "Second" });
		bindSlot<attr::InputData::value>(*select, poll<String>([&source] { return source; }));
		auto now = std::chrono::steady_clock::now();
		const auto run = [&] {
			// Past the poll interval
			now += std::chrono::seconds { 1 };
			::hg::discard = scheduler.tick(now);
			ReflowEngine::tick(state, window, clone(context));
		};
		run();
		ASSERT_EQ(text->getText(), "Second");

		source = None;
		run();
		EXPECT_EQ(text->getText(), "");

		source = Some(String { "Second" });
		run();
		EXPECT_EQ(text->getText(), "Second");

		window->setContent(NullWidget::instance());
	}

	class InputSelectMenu :
		public testing::Test {
	protected:
		sptr<editor::ui::InputSelect> select;
		sptr<engine::reflow::uikit::Text> shown;
		sptr<engine::reflow::Window> window;
		engine::reflow::ReflowState state;
		s32 menus = 0;

	protected:
		void SetUp() override {
			::hg::test::TestWindowManager::install();

			const auto content = make_sptr<uikit::Stack>();
			shown = make_sptr<uikit::Text>();
			select = make_sptr<editor::ui::InputSelect>(clone(content), clone(shown));
			content->setParent(select);
			content->addChild(clone(shown));
			::hg::discard = select->onSelectMenu([this](ref<const SelectMenuEvent>) {
				++menus;
				return EventResponse::eHandled;
			});

			window = make_sptr<Window>();
			window->setClientSize(math::vec2 { 320.F, 240.F });
			window->setContent(select);
			WindowManager::get()->registerWindow(window);
			const LayoutContext context { math::vec2 { 0.F }, math::vec2 { 320.F, 240.F }, 1.F };
			ReflowEngine::tick(state, window, clone(context));
		}

		void TearDown() override {
			engine::reflow::WindowManager::get()->unregisterWindow(window.get());
			window->setContent(engine::reflow::NullWidget::instance());
			state.reset();
			engine::reflow::WindowManager::destroy();
		}

		[[nodiscard]] engine::reflow::EventReply click() {
			return engine::reflow::WindowManager::get()->route(
				window,
				::hg::engine::input::event::MouseButtonEvent { math::ivec2 { 1 }, 1u, true, 0u }
			);
		}

		[[nodiscard]] engine::reflow::EventReply press(const u32 key_, const u16 modifier_ = 0u) {
			return engine::reflow::WindowManager::get()->route(
				window,
				::hg::engine::input::event::KeyboardEvent { key_, true, modifier_ }
			);
		}

		[[nodiscard]] bool menuOpen() const {
			return engine::reflow::WindowManager::get()->hasOpenPopup(window.get());
		}
	};

	TEST_F(InputSelectMenu, LinesUpWithTheWellInsideTheRingSpace) {
		select = editor::ui::makeInputSelect();
		::hg::discard = select->onSelectMenu([](ref<const SelectMenuEvent>) { return EventResponse::eHandled; });
		auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(select);
		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(editor::ui::makeEditorTheme({}));
		auto provider = make_sptr<uikit::ThemeProvider>();
		window->setContent(provider);
		provider->setChild(column);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);
		const LayoutContext context { math::vec2 { 0.F }, math::vec2 { 320.F, 240.F }, 1.F };
		ReflowEngine::tick(state, window, clone(context));

		engine::reflow::WindowManager::get()->focus(window, select);
		::hg::discard = press(::hg::engine::input::key::enter);
		ReflowEngine::tick(state, window, clone(context));

		ASSERT_TRUE(menuOpen());
		const auto popup = window->layers().back()->host.lock();
		const auto well = (*(*select->children())[0]->children())[0];
		ASSERT_GT(well->getLayoutState().layoutOffset.x, select->getLayoutState().layoutOffset.x);
		EXPECT_FLOAT_EQ(popup->getLayoutState().layoutOffset.x, well->getLayoutState().layoutOffset.x);
		EXPECT_GE(
			popup->getLayoutState().layoutOffset.y,
			well->getLayoutState().layoutOffset.y + well->getLayoutState().layoutSize.y
		);
	}

	TEST_F(InputSelectMenu, OpensByKeyboard) {
		namespace key = ::hg::engine::input::key;
		engine::reflow::WindowManager::get()->focus(window, select);
		EXPECT_FALSE(press(key::down).isConsumed());
		EXPECT_FALSE(press(key::space, static_cast<u16>(::hg::engine::input::mod::ctrl)).isConsumed());
		EXPECT_FALSE(press(key::enter, static_cast<u16>(::hg::engine::input::mod::alt)).isConsumed());

		auto opened = 0;
		const std::pair<u32, u16> openers[] {
			{ key::enter, u16 { 0u } },
			{ key::space, u16 { 0u } },
			{ key::down, ::hg::engine::input::mod::alt }
		};
		for (const auto& [code, modifier] : openers) {
			EXPECT_TRUE(press(code, modifier).isConsumed());
			EXPECT_EQ(menus, ++opened);
			EXPECT_TRUE(menuOpen());
			::hg::discard = press(key::escape);
			EXPECT_FALSE(menuOpen());
			EXPECT_EQ(window->getFocusTarget(), static_cast<sptr<engine::reflow::Widget>>(select));
		}
	}

	TEST_F(InputSelectMenu, DisabledReadOnlyAndMissingDoNotOpenByKeyboard) {
		namespace key = ::hg::engine::input::key;
		engine::reflow::WindowManager::get()->focus(window, select);
		const std::function<void(bool)> blockers[] {
			[this](bool on_) { on_ ? select->disable() : select->enable(); },
			[this](bool on_) { select->setReadOnly(on_); },
			[this](bool on_) { select->onBindingMissing(engine::reflow::attr::InputData::value, on_); }
		};

		for (const auto& block : blockers) {
			block(true);
			ASSERT_EQ(window->getFocusTarget(), static_cast<sptr<engine::reflow::Widget>>(select));

			EXPECT_FALSE(press(key::enter).isConsumed());
			EXPECT_FALSE(press(key::space).isConsumed());
			EXPECT_FALSE(press(key::down, ::hg::engine::input::mod::alt).isConsumed());

			EXPECT_EQ(menus, 0);
			EXPECT_FALSE(menuOpen());
			block(false);
		}
	}

	TEST_F(InputSelectMenu, DisabledSelectIgnoresClicks) {
		select->disable();

		EXPECT_FALSE(click().isConsumed());
		EXPECT_EQ(menus, 0);
		EXPECT_FALSE(menuOpen());
	}

	TEST_F(InputSelectMenu, ReadOnlyDoesNotOpen) {
		select->setReadOnly(true);

		EXPECT_FALSE(select->isFocusable());
		EXPECT_FALSE(click().isConsumed());
		EXPECT_EQ(menus, 0);
		EXPECT_FALSE(menuOpen());
	}

	TEST_F(InputSelectMenu, ResetsToTheDefault) {
		auto changes = 0;
		::hg::discard = select->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eHandled;
		});
		select->setDefaultValue(Some(String { "A" }));
		::hg::discard = select->getDataAttributes().update<attr::InputData::value>(String { "B" });
		::hg::discard = click();
		ASSERT_TRUE(menuOpen());
		ASSERT_TRUE(select->isChanged());

		select->reset();

		EXPECT_EQ(select->value(), "A");
		EXPECT_EQ(shown->getText(), "A");
		EXPECT_FALSE(select->isChanged());
		EXPECT_EQ(changes, 1);
		EXPECT_FALSE(menuOpen());
	}

	TEST_F(InputSelectMenu, ResetWithoutDefaultDoesNothing) {
		auto changes = 0;
		::hg::discard = select->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eHandled;
		});
		::hg::discard = select->getDataAttributes().update<attr::InputData::value>(String { "B" });

		select->reset();

		EXPECT_EQ(select->value(), "B");
		EXPECT_EQ(changes, 0);
	}

	TEST_F(InputSelectMenu, MissingValueDoesNotReset) {
		auto changes = 0;
		::hg::discard = select->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eHandled;
		});
		select->setDefaultValue(Some(String { "A" }));
		::hg::discard = select->getDataAttributes().update<attr::InputData::value>(String { "B" });
		select->onBindingMissing(attr::InputData::value, true);

		select->reset();

		EXPECT_EQ(select->value(), "B");
		EXPECT_EQ(shown->getText(), "");
		EXPECT_EQ(changes, 0);
	}

	TEST_F(InputSelectMenu, ReadOnlyClosesTheOpenMenu) {
		::hg::discard = click();
		ASSERT_TRUE(menuOpen());

		select->setReadOnly(true);

		EXPECT_FALSE(menuOpen());
	}

	TEST_F(InputSelectMenu, DisableClosesTheOpenMenu) {
		::hg::discard = click();
		ASSERT_TRUE(menuOpen());

		select->disable();

		EXPECT_FALSE(menuOpen());
	}

	TEST_F(InputSelectMenu, MissingValueClosesTheOpenMenu) {
		BindingScheduler scheduler;
		window->setBindingScheduler(&scheduler);
		Opt<String> source = Some(String { "Second" });
		bindSlot<attr::InputData::value>(*select, poll<String>([&source] { return source; }));
		auto now = std::chrono::steady_clock::now();
		::hg::discard = scheduler.tick(now);
		::hg::discard = click();
		ASSERT_TRUE(menuOpen());

		source = None;
		// Past the poll interval
		now += std::chrono::seconds { 1 };
		::hg::discard = scheduler.tick(now);

		EXPECT_FALSE(menuOpen());
		window->setBindingScheduler(nullptr);
	}

	TEST_F(InputSelectMenu, HighlightFindsTheShownText) {
		const auto showValue = [this](const StringView value_) {
			select->getDataAttributes().update<engine::reflow::attr::InputData::value>(String { value_ });
			select->tick();
		};

		showValue("Second");
		ASSERT_EQ(shown->getText(), "Second");

		EXPECT_TRUE(select->highlightValue("sec"));
		EXPECT_EQ(shown->highlighted(), "sec");
		EXPECT_FALSE(select->highlightValue("unset"));

		// A value like any other, not a placeholder
		showValue("Unset");

		EXPECT_TRUE(select->highlightValue("unset"));
	}

	TEST_F(InputSelectMenu, OpenMenuIsInUse) {
		EXPECT_FALSE(select->isInUse());

		::hg::discard = click();
		ASSERT_TRUE(menuOpen());

		EXPECT_TRUE(select->isInUse());
		// A bound value still arrives
		EXPECT_FALSE(select->isEditing());

		select->disable();
		ASSERT_FALSE(menuOpen());

		EXPECT_FALSE(select->isInUse());
	}
}
