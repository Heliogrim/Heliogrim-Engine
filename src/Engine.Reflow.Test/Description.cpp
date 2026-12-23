#include "pch.h"

/**/

#include "RouterFixture.hpp"

using namespace hg::engine::reflow;
using namespace hg;

namespace ReflowModule {
	namespace {
		[[nodiscard]] Vector<String> classNames(ref<engine::reflow::Widget> widget_) {
			auto names = Vector<String> {};
			TransformTo(widget_.getStaticClassList(), std::back_inserter(names), [](const auto& entry_) {
				return std::visit([](const auto& name_) { return String { StringView { name_ } }; }, entry_);
			});
			return names;
		}

		void expectSurface(ref<const sptr<engine::reflow::Widget>> widget_, const StringView component_) {
			const auto surface = Cast<uikit::Surface>(widget_);
			ASSERT_NE(surface, nullptr);
			EXPECT_EQ(surface->component, String { component_ });
		}

		[[nodiscard]] ReflowUnit abs(const float value_) {
			return ReflowUnit { ReflowUnitType::eAbsolute, value_ };
		}

		[[nodiscard]] engine::color baseTint() {
			return engine::color { 0.2F, 0.2F, 0.2F, 1.F };
		}

		[[nodiscard]] engine::color focusTint() {
			return engine::color { 0.F, 0.5F, 1.F, 1.F };
		}

		[[nodiscard]] math::fvec4 invalidRadius() {
			return math::fvec4 { 3.F, 3.F, 3.F, 3.F };
		}

		[[nodiscard]] engine::color disabledTint() {
			return engine::color { 0.5F, 0.5F, 0.5F, 1.F };
		}

		[[nodiscard]] Vector<theming::Theme> fieldTheme() {
			theming::ComponentStyle field {};
			field.paint.with<attr::PaintStyle::tint>(baseTint());

			theming::StateLayer focus { .mask = StyleStates { InteractiveStateFlagBits::eFocus } };
			focus.paint.with<attr::PaintStyle::tint>(focusTint());
			theming::StateLayer invalid { .mask = StyleStates { InteractiveStateFlagBits::eInvalid } };
			invalid.paint.with<attr::PaintStyle::borderRadius>(invalidRadius());
			field.states.emplace_back(::hg::move(focus));
			field.states.emplace_back(::hg::move(invalid));
			theming::StateLayer disabled { .mask = StyleStates { InteractiveStateFlagBits::eDisable } };
			disabled.paint.with<attr::PaintStyle::tint>(disabledTint());
			field.states.emplace_back(::hg::move(disabled));

			theming::Theme theme {};
			theme.addComponentStyle(uikit::UikitComponentNames::field, ::hg::move(field));

			Vector<theming::Theme> themes {};
			themes.emplace_back(::hg::move(theme));
			return themes;
		}

		[[nodiscard]] engine::color selectedTint() {
			return engine::color { 0.9F, 0.4F, 0.1F, 1.F };
		}

		[[nodiscard]] Vector<theming::Theme> buttonTheme() {
			auto btn = theming::ComponentStyle {};
			btn.paint.with<attr::PaintStyle::tint>(baseTint());

			auto hover = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eHover } };
			hover.paint.with<attr::PaintStyle::tint>(focusTint());
			auto selected = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eSelected } };
			selected.paint.with<attr::PaintStyle::tint>(selectedTint());
			btn.states.emplace_back(::hg::move(hover));
			btn.states.emplace_back(::hg::move(selected));

			auto theme = theming::Theme {};
			theme.addComponentStyle("btn"sv, ::hg::move(btn));

			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(::hg::move(theme));
			return themes;
		}

		struct HostedButton {
			sptr<uikit::Button> button;
			sptr<uikit::Surface> surface;
			sptr<uikit::ThemeProvider> provider;
		};

		[[nodiscard]] HostedButton hostedButton() {
			auto hosted = HostedButton {};
			hosted.button = make_sptr<uikit::Button>();
			hosted.button->set<attr::BoxLayout::minWidth>(abs(50.F));
			hosted.button->set<attr::BoxLayout::minHeight>(abs(20.F));
			hosted.button->set<attr::BoxLayout::maxWidth>(abs(50.F));
			hosted.button->set<attr::BoxLayout::maxHeight>(abs(20.F));

			hosted.surface = uikit::makeStateSurface("btn"sv);
			hosted.button->addChild(hosted.surface);
			hosted.button->addChild(make_sptr<uikit::Text>());

			hosted.provider = make_sptr<uikit::ThemeProvider>();
			hosted.provider->setChild(hosted.button);
			hosted.provider->setProviderThemes(buttonTheme());

			return hosted;
		}

		struct HostedInput {
			sptr<uikit::InputText> input;
			sptr<uikit::Surface> surface;
			sptr<uikit::ThemeProvider> provider;
		};

		[[nodiscard]] HostedInput hostedInput() {
			HostedInput hosted {};
			hosted.input = uikit::makeInputText();
			hosted.surface = Cast<uikit::Surface>(hosted.input->getContent()->children()->front());
			hosted.provider = make_sptr<uikit::ThemeProvider>();
			hosted.provider->setChild(hosted.input);
			hosted.provider->setProviderThemes(fieldTheme());
			return hosted;
		}

		[[nodiscard]] uikit::Desc describedTree() {
			return uikit::desc::Column { .padding = Padding { 4.F }, .colGap = 2.F, .name = "root" }(
				uikit::desc::Label { .minHeight = abs(12.F), .text = String { "a" }, .name = "label" },
				uikit::desc::Surface { .minHeight = abs(20.F), .tint = focusTint(), .name = "field", .component = String { uikit::UikitComponentNames::field } }
			);
		}

		[[nodiscard]] sptr<Widget> imperativeTree() {
			auto label = make_sptr<uikit::Text>();
			label->set<attr::BoxLayout::minHeight>(abs(12.F));
			label->set<attr::TextData::text>(String { "a" });
			label->setName("label"sv);

			auto surface = make_sptr<uikit::Surface>();
			surface->set<attr::BoxLayout::minHeight>(abs(20.F));
			surface->set<attr::PaintStyle::tint>(focusTint());
			surface->instance.with<attr::PaintStyle::tint>(focusTint());
			surface->component = uikit::UikitComponentNames::field;
			surface->setName("field"sv);

			auto column = make_sptr<uikit::VerticalLayout>();
			column->set<attr::BoxLayout::padding>(Padding { 4.F });
			column->set<attr::FlexLayout::colGap>(2.F);
			column->setName("root"sv);
			column->addChild(label);
			column->addChild(surface);
			return column;
		}

		void expectUnit(ref<const ReflowUnit> left_, ref<const ReflowUnit> right_) {
			EXPECT_EQ(left_.type, right_.type);
			EXPECT_EQ(left_.value, right_.value);
		}

		template <class Atom_>
		void expectBox(ref<const Atom_> left_, ref<const Atom_> right_) {
			expectUnit(left_.template get<attr::BoxLayout::minWidth>(), right_.template get<attr::BoxLayout::minWidth>());
			expectUnit(left_.template get<attr::BoxLayout::maxWidth>(), right_.template get<attr::BoxLayout::maxWidth>());
			expectUnit(left_.template get<attr::BoxLayout::minHeight>(), right_.template get<attr::BoxLayout::minHeight>());
			expectUnit(left_.template get<attr::BoxLayout::maxHeight>(), right_.template get<attr::BoxLayout::maxHeight>());
			EXPECT_EQ(left_.template get<attr::BoxLayout::widthGrow>(), right_.template get<attr::BoxLayout::widthGrow>());
			EXPECT_EQ(left_.template get<attr::BoxLayout::widthShrink>(), right_.template get<attr::BoxLayout::widthShrink>());
			EXPECT_EQ(left_.template get<attr::BoxLayout::heightGrow>(), right_.template get<attr::BoxLayout::heightGrow>());
			EXPECT_EQ(left_.template get<attr::BoxLayout::heightShrink>(), right_.template get<attr::BoxLayout::heightShrink>());
			EXPECT_EQ(left_.template get<attr::BoxLayout::padding>(), right_.template get<attr::BoxLayout::padding>());
			EXPECT_EQ(left_.template get<attr::BoxLayout::placement>(), right_.template get<attr::BoxLayout::placement>());
		}
	}

	TEST(Description, MountBuildsTreeAndSetsSlots) {
		const auto root = uikit::mount(
			uikit::desc::Column { .padding = Padding { 4.F } }(
				uikit::desc::Label { .text = String { "a" } },
				uikit::desc::Surface { .minHeight = abs(20.F) }
			)
		);

		const auto column = Cast<uikit::VerticalLayout>(root);
		ASSERT_NE(column, nullptr);
		EXPECT_EQ(column->get<attr::BoxLayout::padding>(), Padding { 4.F });
		ASSERT_EQ(column->children()->size(), 2uLL);

		const auto label = Cast<uikit::Text>(column->children()->front());
		ASSERT_NE(label, nullptr);
		EXPECT_EQ(label->get<attr::TextData::text>(), String { "a" });

		const auto surface = Cast<uikit::Surface>(column->children()->back());
		ASSERT_NE(surface, nullptr);
		expectUnit(surface->get<attr::BoxLayout::minHeight>(), abs(20.F));
	}

	TEST(Description, RefAndFind) {
		sptr<uikit::Surface> field = nullptr;
		const auto root = uikit::mount(
			uikit::desc::Column {}(uikit::desc::Label {}, uikit::desc::Surface { .name = "field", .ref = &field })
		);

		ASSERT_NE(field, nullptr);
		EXPECT_EQ(uikit::find<uikit::Paint>(root, "field"sv), field);
		EXPECT_EQ(uikit::find<uikit::Text>(root, "field"sv), nullptr);
		EXPECT_EQ(uikit::find<uikit::Paint>(root, "missing"sv), nullptr);
	}

	TEST_F(RouterFixture, DescriptionSurfaceShowsCombinedStates) {
		sptr<uikit::Surface> field = nullptr;
		auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(uikit::mount(uikit::desc::Surface {
			.minWidth = abs(50.F),
			.minHeight = abs(20.F),
			.ref = &field,
			.component = String { uikit::UikitComponentNames::field }
		}));
		provider->setProviderThemes(fieldTheme());
		mount(provider);
		provider->cascadeContextChange(false);
		ASSERT_NE(field, nullptr);

		const auto& style = field->getStyleAttributes();
		EXPECT_EQ(style.valueOf<attr::PaintStyle::tint>(), baseTint());

		router.focus(window, field);
		field->setStyleState(InteractiveStateFlagBits::eInvalid, true);
		EXPECT_EQ(style.valueOf<attr::PaintStyle::tint>(), focusTint());
		EXPECT_EQ(style.valueOf<attr::PaintStyle::borderRadius>(), invalidRadius());

		router.blur(window);
		EXPECT_FALSE(field->styleStates() & InteractiveStateFlagBits::eFocus);
		EXPECT_EQ(style.valueOf<attr::PaintStyle::tint>(), baseTint());
		EXPECT_EQ(style.valueOf<attr::PaintStyle::borderRadius>(), invalidRadius());
	}

	TEST_F(RouterFixture, InheritingSurfaceFollowsHostHover) {
		auto hosted = hostedButton();
		mount(hosted.provider);
		hosted.provider->cascadeContextChange(false);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), baseTint());

		move(5.F, 5.F);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), focusTint());
	}

	TEST_F(RouterFixture, InheritingSurfaceDropsHoverOnLeave) {
		auto hosted = hostedButton();
		mount(hosted.provider);
		hosted.provider->cascadeContextChange(false);

		move(5.F, 5.F);
		ASSERT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), focusTint());
		move(200.F, 200.F);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), baseTint());
	}

	TEST(Description, InheritingSurfaceFollowsStoredHostState) {
		auto hosted = hostedButton();
		hosted.provider->cascadeContextChange(false);

		hosted.button->setStyleState(InteractiveStateFlagBits::eSelected, true);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), selectedTint());
		hosted.button->setStyleState(InteractiveStateFlagBits::eSelected, false);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), baseTint());
	}

	TEST(Description, MakeButtonAddsStateSurface) {
		auto text = make_sptr<uikit::Text>();
		const auto button = uikit::makeButton(uikit::TextButtonCreateOptions { .component = "menu-item"sv, .text = ::hg::move(text) });
		const auto surface = Cast<uikit::Surface>(button->children()->front());
		ASSERT_NE(surface, nullptr);

		EXPECT_EQ(surface->component, String { "menu-item" });
		EXPECT_TRUE(surface->inheritStates);
	}

	TEST(Description, MakeButtonWithoutComponentAddsNoSurface) {
		auto text = make_sptr<uikit::Text>();
		const auto button = uikit::makeButton(uikit::TextButtonCreateOptions { .component = ""sv, .text = ::hg::move(text) });
		for (const auto& child : *button->children()) {
			EXPECT_EQ(Cast<uikit::Surface>(child), nullptr);
		}
		EXPECT_EQ(button->children()->size(), 1uz);
	}

	TEST(Description, InheritingSurfaceWithoutParent) {
		const auto surface = uikit::makeStateSurface("btn"sv);
		const auto before = surface->get<attr::PaintStyle::tint>();

		surface->onStyleStatesChanged();
		EXPECT_EQ(surface->get<attr::PaintStyle::tint>(), before);
	}

	TEST(Description, SurfaceAppliesComponentBox) {
		theming::Theme theme {};
		theming::ComponentStyle row {};
		row.box.with<attr::BoxLayout::minHeight>(abs(28.F));
		row.box.with<attr::BoxLayout::maxHeight>(abs(28.F));
		theme.addComponentStyle("row"sv, ::hg::move(row));
		Vector<theming::Theme> themes {};
		themes.emplace_back(::hg::move(theme));

		auto surface = make_sptr<uikit::Surface>();
		surface->component = String { "row"sv };
		auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(surface);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);

		const auto& box = surface->getLayoutAttributes();
		EXPECT_EQ(box.valueOf<attr::BoxLayout::minHeight>().type, ReflowUnitType::eAbsolute);
		EXPECT_FLOAT_EQ(box.valueOf<attr::BoxLayout::minHeight>().value, 28.F);
		EXPECT_FLOAT_EQ(box.valueOf<attr::BoxLayout::maxHeight>().value, 28.F);
	}

	TEST(Description, SurfaceBoxRuleIgnoresStates) {
		theming::Theme theme {};
		theming::ComponentStyle row {};
		row.box.with<attr::BoxLayout::minHeight>(abs(28.F));
		theming::StateLayer hover {};
		hover.mask = StyleStates { InteractiveStateFlagBits::eHover };
		hover.box.with<attr::BoxLayout::minHeight>(abs(40.F));
		row.states.emplace_back(::hg::move(hover));
		theme.addComponentStyle("row"sv, ::hg::move(row));
		Vector<theming::Theme> themes {};
		themes.emplace_back(::hg::move(theme));

		auto surface = make_sptr<uikit::Surface>();
		surface->component = String { "row"sv };
		auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(surface);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);

		surface->setStyleState(InteractiveStateFlagBits::eSelected, true);
		surface->setStyleState(InteractiveStateFlagBits::eHover, true);
		EXPECT_FLOAT_EQ(surface->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, 28.F);
	}

	TEST(Description, SurfaceIgnoresLegacyClassThemes) {
		const engine::color legacyTint { 0.F, 1.F, 0.F, 1.F };
		const math::fvec4 legacyRadius { 7.F, 7.F, 7.F, 7.F };
		theming::Theme theme {};
		theme.addPaintStyle("[Paint]"sv, PaintStyleAttributes {
			legacyTint,
			legacyRadius,
			engine::color { 0.F, 0.F, 0.F, 0.F },
			0.F,
			engine::color { 0.F, 0.F, 0.F, 0.F },
			0.F,
			engine::color { 0.F, 0.F, 0.F, 0.F },
			0.F
		});
		theme.addPaintStyle("[Surface]"sv, PaintStyleAttributes {
			legacyTint,
			legacyRadius,
			engine::color { 0.F, 0.F, 0.F, 0.F },
			0.F,
			engine::color { 0.F, 0.F, 0.F, 0.F },
			0.F,
			engine::color { 0.F, 0.F, 0.F, 0.F },
			0.F
		});
		Vector<theming::Theme> themes {};
		themes.emplace_back(::hg::move(theme));

		sptr<uikit::Surface> field = nullptr;
		auto column = uikit::mount(
			uikit::desc::Column {}(uikit::desc::Surface { .tint = focusTint(), .ref = &field }, uikit::desc::Label {})
		);
		auto paint = make_sptr<uikit::Paint>();
		std::static_pointer_cast<uikit::VerticalLayout>(column)->addChild(paint);

		auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(column);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);
		ASSERT_NE(field, nullptr);

		// The plain paint proves the legacy theme reaches this subtree.
		EXPECT_EQ(paint->get<attr::PaintStyle::tint>(), legacyTint);
		EXPECT_EQ(field->get<attr::PaintStyle::tint>(), focusTint());
		EXPECT_EQ(field->get<attr::PaintStyle::borderRadius>(), PaintStyleAttributes {}.valueOf<attr::PaintStyle::borderRadius>());
	}

	TEST(Description, MatchesImperativeBuild) {
		const auto described = uikit::mount(describedTree());
		const auto imperative = imperativeTree();

		const auto leftColumn = Cast<uikit::VerticalLayout>(described);
		const auto rightColumn = Cast<uikit::VerticalLayout>(imperative);
		ASSERT_NE(leftColumn, nullptr);
		ASSERT_NE(rightColumn, nullptr);
		expectBox(*leftColumn, *rightColumn);
		EXPECT_EQ(leftColumn->get<attr::FlexLayout::colGap>(), rightColumn->get<attr::FlexLayout::colGap>());
		EXPECT_EQ(leftColumn->get<attr::FlexLayout::rowGap>(), rightColumn->get<attr::FlexLayout::rowGap>());
		EXPECT_EQ(leftColumn->get<attr::FlexLayout::align>(), rightColumn->get<attr::FlexLayout::align>());
		EXPECT_EQ(leftColumn->get<attr::FlexLayout::justify>(), rightColumn->get<attr::FlexLayout::justify>());
		EXPECT_EQ(described->getName(), imperative->getName());
		ASSERT_EQ(leftColumn->children()->size(), rightColumn->children()->size());

		const auto leftLabel = Cast<uikit::Text>(leftColumn->children()->front());
		const auto rightLabel = Cast<uikit::Text>(rightColumn->children()->front());
		ASSERT_NE(leftLabel, nullptr);
		ASSERT_NE(rightLabel, nullptr);
		expectBox(*leftLabel, *rightLabel);
		EXPECT_EQ(leftLabel->get<attr::TextData::text>(), rightLabel->get<attr::TextData::text>());
		EXPECT_EQ(leftLabel->get<attr::TextStyle::fontSize>(), rightLabel->get<attr::TextStyle::fontSize>());
		EXPECT_EQ(leftLabel->get<attr::TextStyle::color>(), rightLabel->get<attr::TextStyle::color>());
		EXPECT_EQ(leftLabel->getName(), rightLabel->getName());

		const auto leftSurface = Cast<uikit::Surface>(leftColumn->children()->back());
		const auto rightSurface = Cast<uikit::Surface>(rightColumn->children()->back());
		ASSERT_NE(leftSurface, nullptr);
		ASSERT_NE(rightSurface, nullptr);
		expectBox(*leftSurface, *rightSurface);
		EXPECT_EQ(leftSurface->get<attr::PaintStyle::tint>(), rightSurface->get<attr::PaintStyle::tint>());
		EXPECT_EQ(leftSurface->get<attr::PaintStyle::borderRadius>(), rightSurface->get<attr::PaintStyle::borderRadius>());
		EXPECT_EQ(leftSurface->component, rightSurface->component);
		EXPECT_EQ(leftSurface->getName(), rightSurface->getName());
	}

	TEST_F(RouterFixture, FieldSurfaceFollowsInputFocus) {
		auto hosted = hostedInput();
		ASSERT_NE(hosted.surface, nullptr);
		size(hosted.input->getContent(), 80.F);
		mount(hosted.provider);
		hosted.provider->cascadeContextChange(false);
		ASSERT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), baseTint());

		mouse(5, 5, true);
		mouse(5, 5, false);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), focusTint());

		router.blur(window);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), baseTint());
	}

	TEST(Description, FieldSurfaceShowsStoredInvalid) {
		auto hosted = hostedInput();
		ASSERT_NE(hosted.surface, nullptr);
		hosted.provider->cascadeContextChange(false);

		hosted.input->setStyleState(InteractiveStateFlagBits::eInvalid, true);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::borderRadius>(), invalidRadius());
		hosted.input->setStyleState(InteractiveStateFlagBits::eInvalid, false);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), baseTint());
		EXPECT_NE(hosted.surface->get<attr::PaintStyle::borderRadius>(), invalidRadius());
	}

	TEST(Description, DisableSyncsFieldSurface) {
		auto hosted = hostedInput();
		ASSERT_NE(hosted.surface, nullptr);
		hosted.provider->cascadeContextChange(false);

		hosted.input->disable();
		EXPECT_TRUE(hosted.input->styleStates() & InteractiveStateFlagBits::eDisable);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), disabledTint());

		hosted.input->enable();
		EXPECT_FALSE(hosted.input->styleStates() & InteractiveStateFlagBits::eDisable);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), baseTint());
	}

	TEST_F(RouterFixture, DisableKeepsFocusAndHoverButShowsDisabledLook) {
		auto hosted = hostedInput();
		ASSERT_NE(hosted.surface, nullptr);
		size(hosted.input->getContent(), 80.F);
		mount(hosted.provider);
		hosted.provider->cascadeContextChange(false);

		move(5.F, 5.F);
		mouse(5, 5, true);
		mouse(5, 5, false);
		ASSERT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), focusTint());

		// The disable layer sorts last in the theme, so it wins over the focus and hover that stay set.
		hosted.input->disable();
		EXPECT_TRUE(hosted.input->styleStates() & InteractiveStateFlagBits::eFocus);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), disabledTint());

		hosted.input->enable();
		EXPECT_FALSE(hosted.input->styleStates() & InteractiveStateFlagBits::eDisable);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::tint>(), focusTint());
	}

	TEST_F(RouterFixture, ReenabledInputStaysFocusedAndAcceptsKeys) {
		auto hosted = hostedInput();
		size(hosted.input->getContent(), 80.F);
		mount(hosted.provider);
		hosted.provider->cascadeContextChange(false);

		mouse(5, 5, true);
		mouse(5, 5, false);
		ASSERT_TRUE(hosted.input->state().isFocus());

		hosted.input->disable();
		hosted.input->enable();

		EXPECT_TRUE(hosted.input->state().isFocus());
		EXPECT_TRUE(hosted.input->styleStates() & InteractiveStateFlagBits::eFocus);
		EXPECT_TRUE(key(0x31u).isConsumed());
	}

	TEST(Description, RejectedValueShowsInvalidLayerUntilFixed) {
		auto hosted = hostedInput();
		ASSERT_NE(hosted.surface, nullptr);
		hosted.provider->cascadeContextChange(false);
		EXPECT_NE(hosted.surface->get<attr::PaintStyle::borderRadius>(), invalidRadius());

		const auto max = std::numeric_limits<String::size_type>::max();
		hosted.input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 1uz, max });
		hosted.input->updateValueAndValidity(false, false);
		EXPECT_TRUE(hosted.input->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_EQ(hosted.surface->get<attr::PaintStyle::borderRadius>(), invalidRadius());

		hosted.input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 0uz, max });
		hosted.input->updateValueAndValidity(false, false);
		EXPECT_FALSE(hosted.input->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_NE(hosted.surface->get<attr::PaintStyle::borderRadius>(), invalidRadius());
	}

	TEST(Description, ValidationKeepsDisabledInputDisabled) {
		auto hosted = hostedInput();
		hosted.input->disable();
		ASSERT_FALSE(hosted.input->isEnabled());

		hosted.input->updateValueAndValidity(false, false);
		EXPECT_FALSE(hosted.input->isEnabled());

		const auto max = std::numeric_limits<String::size_type>::max();
		hosted.input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 1uz, max });
		hosted.input->updateValueAndValidity(false, false);
		EXPECT_FALSE(hosted.input->isEnabled());
		EXPECT_TRUE(hosted.input->styleStates() & InteractiveStateFlagBits::eInvalid);
	}

	namespace {
		struct FollowerProbe final :
			public uikit::Surface {
			u32 notified = 0u;

			void onStyleStatesChanged() override {
				++notified;
				uikit::Surface::onStyleStatesChanged();
			}
		};
	}

	TEST(Description, StateFollowerRestylesWithInput) {
		const auto input = uikit::makeInputText();
		const auto follower = make_sptr<FollowerProbe>();
		input->setStateFollower(follower.get());

		input->setStyleState(InteractiveStateFlagBits::eInvalid, true);
		EXPECT_GT(follower->notified, 0u);

		input->setStateFollower(nmpt<Widget> {});
		const auto seen = follower->notified;
		input->setStyleState(InteractiveStateFlagBits::eInvalid, false);
		EXPECT_EQ(follower->notified, seen);
	}

	TEST(Description, MakeFieldSurfaceHostsInputInFieldComponent) {
		const auto input = uikit::makeInputText();
		const auto surface = uikit::makeFieldSurface(*input);
		ASSERT_NE(surface, nullptr);
		EXPECT_EQ(surface->stateHost.get(), input.get());
		EXPECT_EQ(surface->component, String { uikit::UikitComponentNames::field });
	}

	TEST(Description, MakeInputFloatHasFieldSurface) {
		const auto input = uikit::makeInputFloat();
		const auto surface = Cast<uikit::Surface>(input->getContent()->children()->front());
		ASSERT_NE(surface, nullptr);
		EXPECT_EQ(surface->component, String { uikit::UikitComponentNames::field });
		EXPECT_EQ(surface->stateHost.get(), input.get());
	}

	TEST(Description, FieldContentIsHostWellAndRow) {
		const auto input = uikit::makeInputText();
		const auto content = input->getContent();
		EXPECT_EQ(classNames(*content), Vector<String> { String { uikit::UikitComponentNames::fieldHost } });

		ASSERT_EQ(content->children()->size(), 2u);
		ASSERT_NO_FATAL_FAILURE(expectSurface((*content->children())[0], uikit::UikitComponentNames::field););
		const auto row = Cast<uikit::HorizontalLayout>((*content->children())[1]);
		ASSERT_NE(row, nullptr);

		ASSERT_EQ(row->children()->size(), 3u);
		ASSERT_NO_FATAL_FAILURE(expectSurface((*row->children())[0], uikit::UikitComponentNames::fieldPad););
		EXPECT_EQ((*row->children())[1], input->valueText());
		ASSERT_NO_FATAL_FAILURE(expectSurface((*row->children())[2], uikit::UikitComponentNames::fieldPad););

		EXPECT_EQ(classNames(*input->valueText()), (Vector<String> { String { uikit::UikitComponentNames::fieldText }, String { "[Text]" } }));
		EXPECT_EQ(input->valueText()->stateHost.lock(), input);
	}

	TEST(Description, FieldUnitSitsAfterValueText) {
		const auto input = uikit::makeInputFloat("m");
		const auto row = Cast<uikit::HorizontalLayout>((*input->getContent()->children())[1]);
		ASSERT_NE(row, nullptr);

		ASSERT_EQ(row->children()->size(), 5u);
		ASSERT_NO_FATAL_FAILURE(expectSurface((*row->children())[0], uikit::UikitComponentNames::fieldPad););
		EXPECT_EQ((*row->children())[1], input->valueText());
		ASSERT_NO_FATAL_FAILURE(expectSurface((*row->children())[2], uikit::UikitComponentNames::fieldGap););
		const auto unit = Cast<uikit::Text>((*row->children())[3]);
		ASSERT_NE(unit, nullptr);
		EXPECT_EQ(unit->getText(), "m");
		EXPECT_EQ(classNames(*unit), (Vector<String> { String { uikit::UikitComponentNames::fieldUnitText }, String { "[Text]" } }));
		EXPECT_EQ(unit->stateHost.lock(), input);
		ASSERT_NO_FATAL_FAILURE(expectSurface((*row->children())[4], uikit::UikitComponentNames::fieldPad););

		const auto& box = input->valueText()->getLayoutAttributes();
		EXPECT_EQ(box.valueOf<attr::BoxLayout::widthGrow>(), 1.F);
		EXPECT_EQ(box.valueOf<attr::BoxLayout::widthShrink>(), 1.F);
		EXPECT_EQ(box.valueOf<attr::BoxLayout::minWidth>().type, ReflowUnitType::eAbsolute);
		EXPECT_EQ(box.valueOf<attr::BoxLayout::minWidth>().value, 0.F);

		// A number field keeps an empty unit as the slot of the scrub delta
		const auto plain = uikit::makeInputFloat();
		const auto plainRow = Cast<uikit::HorizontalLayout>((*plain->getContent()->children())[1]);
		ASSERT_NE(plainRow, nullptr);
		ASSERT_EQ(plainRow->children()->size(), 5u);
		const auto empty = Cast<uikit::Text>((*plainRow->children())[3]);
		ASSERT_NE(empty, nullptr);
		EXPECT_EQ(empty->getText(), "");

		const auto field = uikit::makeInputText();
		const auto fieldRow = Cast<uikit::HorizontalLayout>((*field->getContent()->children())[1]);
		ASSERT_NE(fieldRow, nullptr);
		EXPECT_EQ(fieldRow->children()->size(), 3u);
	}

	TEST(Description, MonoFieldUsesMonoKey) {
		const auto input = uikit::makeInputText(uikit::UikitComponentNames::fieldMonoText);
		const auto expected = Vector<String> { String { uikit::UikitComponentNames::fieldMonoText }, String { "[Text]" } };
		EXPECT_EQ(classNames(*input->valueText()), expected);
	}

	TEST(Description, TextInButtonAndCardResolvesProviderTheme) {
		const engine::color blue { 0.F, 0.F, 1.F, 1.F };

		theming::Theme theme {};
		TextStyleAttributes textStyle {};
		textStyle.update<attr::TextStyle::color>(blue);
		theme.addTextStyle("[Text]"sv, ::hg::move(textStyle));
		Vector<theming::Theme> themes {};
		themes.emplace_back(::hg::move(theme));

		auto text = make_sptr<uikit::Text>();
		const auto card = uikit::makeCard(
			uikit::CardCreateOptions {
				.children = uikit::makeButton(uikit::TextButtonCreateOptions { .text = SharedPtr<uikit::Text> { text } })
			}
		);
		const auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(card);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);

		EXPECT_EQ(text->get<attr::TextStyle::color>(), blue);
	}

	TEST(Description, InputTextValueFallsBackToTextStyle) {
		const engine::color blue { 0.F, 0.F, 1.F, 1.F };

		theming::Theme theme {};
		TextStyleAttributes textStyle {};
		textStyle.update<attr::TextStyle::color>(blue);
		theme.addTextStyle("[Text]"sv, ::hg::move(textStyle));
		Vector<theming::Theme> themes {};
		themes.emplace_back(::hg::move(theme));

		const auto input = uikit::makeInputText();
		const auto text = input->valueText();
		ASSERT_NE(text, nullptr);

		const auto provider = make_sptr<uikit::ThemeProvider>();
		provider->setChild(input);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);

		EXPECT_EQ(text->get<attr::TextStyle::color>(), blue);
	}
}
