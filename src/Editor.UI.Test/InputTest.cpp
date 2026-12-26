#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>

import Editor.UI;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;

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
		using namespace engine::reflow;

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
		using namespace engine::reflow;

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
}
