#include "pch.h"

/**/

#include "RouterFixture.hpp"

using namespace hg::engine::reflow;
using namespace hg;

namespace ReflowModule {
	namespace {
		class HookProbe final :
			public uikit::Paint {
		public:
			u32 calls = 0u;

			void onStyleStatesChanged() override {
				++calls;
			}
		};
	}

	namespace {
		class CountingPaint :
			public uikit::Paint {
		public:
			u32 calls = 0u;

			void onStyleStatesChanged() override {
				++calls;
			}
		};
	}

	TEST_F(RouterFixture, StyleStateRouterHookFiresOncePerRealChange) {
		auto leaf = make_sptr<ProbeWidget<CountingPaint>>("p", &log);
		size(leaf, 100.F);
		mount(leaf);

		move(5.F, 5.F);
		const auto afterEnter = leaf->calls;
		EXPECT_GE(afterEnter, 1u);
		move(6.F, 6.F);
		EXPECT_EQ(leaf->calls, afterEnter);

		mouse(5, 5, true, 0u);
		const auto afterPress = leaf->calls;
		EXPECT_GT(afterPress, afterEnter);
		mouse(5, 5, true, 1u);
		EXPECT_EQ(leaf->calls, afterPress);
	}

	TEST_F(RouterFixture, StyleStateRouterStatesAppear) {
		c->focusable = true;
		move(5.F, 5.F);
		mouse(5, 5, true);
		mouse(5, 5, false);

		const auto states = c->styleStates();
		EXPECT_TRUE(states & InteractiveStateFlagBits::eHover);
		EXPECT_TRUE(states & InteractiveStateFlagBits::eFocus);
		EXPECT_FALSE(states & InteractiveStateFlagBits::ePress);
	}

	TEST_F(RouterFixture, StyleStateStoredStatesCombine) {
		c->setStyleState(InteractiveStateFlagBits::eSelected, true);
		c->setStyleState(InteractiveStateFlagBits::eInvalid, true);

		const auto states = c->styleStates();
		EXPECT_TRUE(states & InteractiveStateFlagBits::eSelected);
		EXPECT_TRUE(states & InteractiveStateFlagBits::eInvalid);
		EXPECT_FALSE(states & InteractiveStateFlagBits::eDisable);
	}

	TEST_F(RouterFixture, StyleStateChangeHookFiresOncePerChange) {
		HookProbe probe {};
		probe.setStyleState(InteractiveStateFlagBits::eDisable, true);
		probe.setStyleState(InteractiveStateFlagBits::eDisable, true);
		EXPECT_EQ(probe.calls, 1u);

		probe.setStyleState(InteractiveStateFlagBits::eDisable, false);
		EXPECT_EQ(probe.calls, 2u);
	}

	namespace {
		[[nodiscard]] engine::color followBase() {
			return engine::color { 0.1F, 0.2F, 0.3F, 1.F };
		}

		[[nodiscard]] engine::color followSelected() {
			return engine::color { 0.7F, 0.6F, 0.5F, 1.F };
		}

		[[nodiscard]] sptr<uikit::ThemeProvider> mountFollower(ref<const sptr<Widget>> child_) {
			auto style = theming::ComponentStyle {};
			style.text.with<attr::TextStyle::color>(followBase());
			style.image.with<attr::ImageStyle::tint>(followBase());

			auto selected = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eSelected } };
			selected.text.with<attr::TextStyle::color>(followSelected());
			selected.image.with<attr::ImageStyle::tint>(followSelected());
			style.states.emplace_back(::hg::move(selected));

			auto theme = theming::Theme {};
			theme.addComponentStyle("t"sv, ::hg::move(style));
			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(::hg::move(theme));

			auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(child_);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);
			return provider;
		}
	}

	TEST(StyleState, TextFollowsHostSelected) {
		const auto button = make_sptr<uikit::Button>();
		const auto text = make_sptr<uikit::Text>();
		text->getStaticClassList().add("t"sv);
		text->stateHost = button;
		const auto provider = mountFollower(text);

		ASSERT_EQ(text->get<attr::TextStyle::color>(), followBase());

		button->setStyleState(InteractiveStateFlagBits::eSelected, true);
		text->onStyleStatesChanged();
		EXPECT_EQ(text->get<attr::TextStyle::color>(), followSelected());

		button->setStyleState(InteractiveStateFlagBits::eSelected, false);
		text->onStyleStatesChanged();
		EXPECT_EQ(text->get<attr::TextStyle::color>(), followBase());
	}

	TEST(StyleState, ImageFollowsHostSelected) {
		const auto button = make_sptr<uikit::Button>();
		const auto image = make_sptr<uikit::Image>();
		image->getStaticClassList().add("t"sv);
		image->stateHost = button;
		const auto provider = mountFollower(image);

		ASSERT_EQ(image->get<attr::ImageStyle::tint>(), followBase());

		button->setStyleState(InteractiveStateFlagBits::eSelected, true);
		image->onStyleStatesChanged();
		EXPECT_EQ(image->get<attr::ImageStyle::tint>(), followSelected());

		button->setStyleState(InteractiveStateFlagBits::eSelected, false);
		image->onStyleStatesChanged();
		EXPECT_EQ(image->get<attr::ImageStyle::tint>(), followBase());
	}

	TEST(StyleState, ButtonForwardsStatesToHostedImage) {
		const auto button = make_sptr<uikit::Button>();
		const auto image = make_sptr<uikit::Image>();
		image->getStaticClassList().add("t"sv);
		image->stateHost = button;
		button->addChild(image);
		const auto provider = mountFollower(button);

		ASSERT_EQ(image->get<attr::ImageStyle::tint>(), followBase());

		button->setStyleState(InteractiveStateFlagBits::eSelected, true);
		EXPECT_EQ(image->get<attr::ImageStyle::tint>(), followSelected());

		button->setStyleState(InteractiveStateFlagBits::eSelected, false);
		EXPECT_EQ(image->get<attr::ImageStyle::tint>(), followBase());
	}

	TEST(StyleState, TextWithoutHostIgnoresParentStates) {
		const auto button = make_sptr<uikit::Button>();
		const auto text = make_sptr<uikit::Text>();
		text->getStaticClassList().add("t"sv);
		button->addChild(text);
		const auto provider = mountFollower(button);

		button->setStyleState(InteractiveStateFlagBits::eSelected, true);
		text->onStyleStatesChanged();
		EXPECT_EQ(text->get<attr::TextStyle::color>(), followBase());
	}

	TEST(StyleState, HostedTextResetsLayerOnlySlot) {
		auto selected = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eSelected } };
		selected.text.with<attr::TextStyle::color>(followSelected());
		selected.image.with<attr::ImageStyle::tint>(followSelected());
		auto style = theming::ComponentStyle {};
		style.states.emplace_back(::hg::move(selected));
		auto theme = theming::Theme {};
		theme.addComponentStyle("t"sv, ::hg::move(style));
		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(::hg::move(theme));

		const auto button = make_sptr<uikit::Button>();
		const auto text = make_sptr<uikit::Text>();
		text->getStaticClassList().add("t"sv);
		text->stateHost = button;
		const auto image = make_sptr<uikit::Image>();
		image->getStaticClassList().add("t"sv);
		image->stateHost = button;
		const auto box = make_sptr<uikit::HorizontalLayout>();
		box->addChild(text);
		box->addChild(image);

		const auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(box);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);

		const auto textDefault = text->get<attr::TextStyle::color>();
		const auto imageDefault = image->get<attr::ImageStyle::tint>();

		button->setStyleState(InteractiveStateFlagBits::eSelected, true);
		text->onStyleStatesChanged();
		image->onStyleStatesChanged();
		ASSERT_EQ(text->get<attr::TextStyle::color>(), followSelected());
		ASSERT_EQ(image->get<attr::ImageStyle::tint>(), followSelected());

		button->setStyleState(InteractiveStateFlagBits::eSelected, false);
		text->onStyleStatesChanged();
		image->onStyleStatesChanged();
		EXPECT_EQ(text->get<attr::TextStyle::color>(), textDefault);
		EXPECT_EQ(image->get<attr::ImageStyle::tint>(), imageDefault);
	}

	TEST_F(RouterFixture, ForcedHoverAndPressMergeWithLiveState) {
		c->setStyleState(InteractiveStateFlagBits::eHover, true);
		c->setStyleState(InteractiveStateFlagBits::ePress, true);
		EXPECT_TRUE(c->styleStates() & InteractiveStateFlagBits::eHover);
		EXPECT_TRUE(c->styleStates() & InteractiveStateFlagBits::ePress);

		move(5.F, 5.F);
		c->setStyleState(InteractiveStateFlagBits::eHover, false);
		c->setStyleState(InteractiveStateFlagBits::ePress, false);
		EXPECT_TRUE(c->styleStates() & InteractiveStateFlagBits::eHover);
		EXPECT_FALSE(c->styleStates() & InteractiveStateFlagBits::ePress);
	}

	TEST(StyleState, TextTakesComponentBoxRule) {
		auto style = theming::ComponentStyle {};
		style.box.with<attr::BoxLayout::padding>(Padding { 12.F, 0.F, 12.F, 0.F });
		style.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, 28.F });

		auto theme = theming::Theme {};
		theme.addComponentStyle("t"sv, ::hg::move(style));
		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(::hg::move(theme));

		const auto text = make_sptr<uikit::Text>();
		text->getStaticClassList().add("t"sv);

		const auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(text);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);

		EXPECT_EQ(text->getLayoutAttributes().valueOf<attr::BoxLayout::padding>(), Padding(12.F, 0.F, 12.F, 0.F));
		const auto expectedMin = ReflowUnit { ReflowUnitType::eAbsolute, 28.F };
		EXPECT_EQ(text->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>(), expectedMin);
	}
}
