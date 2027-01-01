#include "pch.h"

/**/

#include <Editor.UI/Widget/FoldHeader.hpp>
#include <Editor.UI/Widget/Section.hpp>
#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Common/__macro.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>

import Editor.UI;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		namespace eui = hg::editor::ui;

		[[nodiscard]] sptr<Widget> partOf(ref<const sptr<Widget>> widget_, const u32 idx_);

		[[nodiscard]] sptr<Widget> rowOf(ref<const sptr<Widget>> fold_);

		[[nodiscard]] std::string chevronOf(ref<const sptr<Widget>> fold_);

		/// Lower edge of what is drawn, and of what its scissors leave, between two heights
		[[nodiscard]] math::vec2 drawnBottoms(ref<const ReflowCommandBuffer> buffer_, const f32 from_, const f32 to_);

		// Reports whether a scissor was up while it was drawn
		struct ScissorProbe :
			public uikit::Paint {
		public:
			bool clipped = false;

		public:
			void render(const ptr<ReflowCommandBuffer> cmd_) override {
				clipped = cmd_->scissorCull(math::vec2 { -1000.F }, math::vec2 { 1.F });
			}
		};

		// Runs its hook once when it loses the focus
		struct BlurProbe :
			public uikit::Paint {
		public:
			std::function<void()> hook;

		public:
			[[nodiscard]] bool isFocusable() const noexcept override {
				return true;
			}

			EventReply invokeOnBlur(ref<const FocusEvent> event_) override {
				if (const auto call = std::exchange(hook, {})) {
					call();
				}
				return uikit::Paint::invokeOnBlur(event_);
			}
		};

		struct Section :
			public testing::Test {
		public:
			BindingScheduler scheduler;
			ReflowState state;
			LayoutContext ctx {
				.localOffset = math::vec2 { 0.F },
				.localSize = math::vec2 { 400.F, 600.F },
				.localScale = 1.F
			};
			sptr<Window> window;
			sptr<eui::Collapse> section;
			sptr<eui::Collapse> advanced;
			sptr<uikit::Paint> icon;
			sptr<uikit::InputFloat> field;
			sptr<uikit::InputFloat> after;
			std::vector<bool> toggles;

		public:
			[[nodiscard]] static ref<WindowManager> router() {
				return *WindowManager::get();
			}

			void tick() {
				ReflowEngine::tick(state, window, clone(ctx));
				ReflowEngine::tick(state, window, clone(ctx));
			}

			void SetUp() override {
				TestWindowManager::install();

				icon = make_sptr<uikit::Paint>();
				auto& box = icon->getLayoutAttributes();
				box.update<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 10.F });
				box.update<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, 10.F });
				box.update<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, 20.F });
				box.update<attr::BoxLayout::maxHeight>({ ReflowUnitType::eAbsolute, 20.F });

				section = eui::makeSection("Transform", icon);
				advanced = eui::makeAdvancedFold(7u, "mass, damping");
				field = uikit::makeInputFloat();
				after = uikit::makeInputFloat();
				section->setContent(clone(field));
				section->onToggle = [this](const bool collapsed_) { toggles.push_back(collapsed_); };

				auto column = make_sptr<uikit::VerticalLayout>();
				column->set<attr::FlexLayout::rowGap>(0.F);
				column->addChild(section);
				column->addChild(advanced);
				column->addChild(after);

				auto themes = Vector<engine::reflow::theming::Theme> {};
				themes.emplace_back(eui::makeEditorTheme({}));
				auto provider = make_sptr<uikit::ThemeProvider>();
				provider->setChild(column);
				provider->setProviderThemes(::hg::move(themes));
				provider->cascadeContextChange(false);

				window = make_sptr<Window>();
				window->setClientSize(math::vec2 { 400.F, 600.F });
				auto scope = make_sptr<FocusScope>(FocusScopeKind::ePanel);
				window->setContent(scope);
				scope->setContent(provider);
				router().registerWindow(window);
				tick();
			}

			void TearDown() override {
				router().unregisterWindow(window.get());
				state.reset();
				WindowManager::destroy();
			}

			[[nodiscard]] sptr<Widget> header() const {
				return partOf(section, 0);
			}

			[[nodiscard]] static math::vec2 offsetOf(ref<const sptr<Widget>> widget_) {
				return widget_->getLayoutState().layoutOffset;
			}

			[[nodiscard]] static math::vec2 sizeOf(ref<const sptr<Widget>> widget_) {
				return widget_->getLayoutState().layoutSize;
			}

			[[nodiscard]] static math::ivec2 center(ref<const sptr<Widget>> widget_) {
				const auto at = offsetOf(widget_) + sizeOf(widget_) * 0.5F;
				return math::ivec2 { static_cast<s32>(at.x), static_cast<s32>(at.y) };
			}

			void hover(ref<const sptr<Widget>> widget_) const {
				const auto at = offsetOf(widget_) + sizeOf(widget_) * 0.5F;
				router().route(window, engine::input::event::MouseMoveEvent { at, math::fvec2 { 0.F }, 0u, 0u });
			}

			void mouse(ref<const sptr<Widget>> widget_, const u16 button_, const bool down_) const {
				router().route(window, engine::input::event::MouseButtonEvent { center(widget_), button_, down_, 0u });
			}

			void key(const u32 key_) {
				router().route(window, engine::input::event::KeyboardEvent { key_, true, 0u });
				tick();
			}

			[[nodiscard]] Vector<math::vec2> geometry() const {
				auto result = Vector<math::vec2> {};
				const auto row = rowOf(section);
				for (const auto& widget : { header(), partOf(row, 0), partOf(row, 2), partOf(row, 4) }) {
					result.emplace_back(offsetOf(widget));
					result.emplace_back(sizeOf(widget));
				}
				return result;
			}
		};

		TEST_F(Section, ClickEnterAndSpaceToggle) {
			field->setEditText("4");

			mouse(header(), 1u, true);
			mouse(header(), 1u, false);

			EXPECT_TRUE(section->isCollapsed());
			EXPECT_EQ(field->value(), 4.);
			EXPECT_FALSE(field->isDirty());

			key(engine::input::key::enter);
			EXPECT_FALSE(section->isCollapsed());
			key(engine::input::key::space);
			EXPECT_TRUE(section->isCollapsed());
			EXPECT_EQ(toggles, (std::vector<bool> { true, false, true }));
		}

		TEST_F(Section, RightClickDoesNotToggle) {
			mouse(header(), 2u, true);
			mouse(header(), 2u, false);

			EXPECT_FALSE(section->isCollapsed());
			EXPECT_TRUE(toggles.empty());
		}

		TEST_F(Section, ReleaseWithoutPressDoesNotToggle) {
			mouse(header(), 1u, false);

			EXPECT_FALSE(section->isCollapsed());
			EXPECT_TRUE(toggles.empty());
		}

		TEST_F(Section, SetCollapsedIsSilent) {
			section->setCollapsed(true);

			EXPECT_TRUE(section->isCollapsed());

			section->setCollapsed(false);

			EXPECT_FALSE(section->isCollapsed());
			EXPECT_TRUE(toggles.empty());
		}

		TEST_F(Section, ClosingMovesFocusToTheHeader) {
			router().focus(window, after);
			section->collapse();
			EXPECT_EQ(window->getFocusTarget(), after);

			section->expand();
			router().focus(window, field);
			section->collapse();
			EXPECT_EQ(window->getFocusTarget(), header());
		}

		TEST_F(Section, TabSkipsAClosedBody) {
			section->collapse();
			tick();
			router().focus(window, header());
			key('\t');
			EXPECT_EQ(window->getFocusTarget(), partOf(advanced, 0));
			key('\t');
			EXPECT_EQ(window->getFocusTarget(), after);
		}

		TEST_F(Section, HeaderKeepsItsSizeInEveryState) {
			const auto idle = geometry();
			ASSERT_GT(sizeOf(header()).y, 0.F);

			hover(header());
			tick();
			EXPECT_EQ(geometry(), idle);
			router().focus(window, header());
			tick();
			EXPECT_EQ(geometry(), idle);
			// Closed, only the 4 px towards the first row go; nothing in the header moves
			section->collapse();
			tick();
			auto closed = idle;
			closed[1].y -= 4.F;
			EXPECT_EQ(geometry(), closed);
			section->expand();
			tick();
			EXPECT_EQ(geometry(), idle);
		}

		TEST_F(Section, ChevronShowsTheState) {
			EXPECT_EQ(chevronOf(section), "\u25BE");
			section->collapse();
			EXPECT_EQ(chevronOf(section), "\u203A");
			section->expand();
			EXPECT_EQ(chevronOf(section), "\u25BE");
		}

		TEST_F(Section, OnlyAnOpenFoldKeepsAGapTowardsItsFirstRow) {
			const auto sectionHeight = [&] { return sizeOf(header()).y; };
			const auto advancedHeight = [&] { return sizeOf(partOf(advanced, 0)).y; };
			const auto closedAdvanced = advancedHeight();

			advanced->expand();
			tick();
			EXPECT_EQ(advancedHeight(), closedAdvanced + 4.F);
			advanced->collapse();
			tick();
			EXPECT_EQ(advancedHeight(), closedAdvanced);

			const auto openSection = sectionHeight();
			section->collapse();
			tick();
			EXPECT_EQ(sectionHeight(), openSection - 4.F);

			section->expand();
			tick();
			EXPECT_EQ(sectionHeight(), openSection);
		}

		TEST_F(Section, TheClosedArrowSitsAPixelAboveTheOpenOne) {
			for (const auto& fold : { section, advanced }) {
				const auto head = partOf(fold, 0);
				// Middle of the text, from the top of the header
				const auto arrow = [&] {
					const auto chevron = Cast<uikit::Text>(partOf(partOf(rowOf(fold), 0), 0));
					return center(chevron).y - offsetOf(head).y;
				};

				fold->expand();
				tick();
				const auto open = arrow();
				fold->collapse();
				tick();
				EXPECT_EQ(arrow(), open - 1.F);
				fold->expand();
				tick();
				EXPECT_EQ(arrow(), open);
			}
		}

		TEST_F(Section, AdvancedStartsClosed) {
			EXPECT_TRUE(advanced->isCollapsed());
			EXPECT_EQ(chevronOf(advanced), "\u203A");
			const auto head = Cast<eui::FoldHeader>(partOf(advanced, 0));
			ASSERT_NE(head->titleText(), nullptr);
			EXPECT_EQ(head->titleText()->getText(), "Advanced \u00B7 7 more");
		}

		TEST_F(Section, LongHintDoesNotPushTheTitle) {
			const auto head = Cast<eui::FoldHeader>(partOf(advanced, 0));
			const auto title = head->titleText();
			ASSERT_NE(title, nullptr);
			const auto before = offsetOf(title);
			head->setTrailing(std::string(400, 'x'));
			tick();

			const auto hint = Cast<uikit::Text>(partOf(rowOf(advanced), 4));
			EXPECT_EQ(hint->getText().size(), 400u);
			EXPECT_TRUE(hint->ellipsizes());
			EXPECT_GT(hint->getShrinkFactor().x, 0.F);
			EXPECT_EQ(title->getShrinkFactor().x, 0.F);
			EXPECT_EQ(offsetOf(title), before);
		}

		TEST_F(Section, ThemePlacesHeaderChevronTitleAndHairline) {
			// no font: texts measure nothing, so the 20 px icon sets the row's height
			const auto surface = partOf(header(), 0);
			const auto row = rowOf(section);
			const auto slot = partOf(row, 0);
			const auto title = partOf(row, 4);
			const auto check = [&](const f32 headGap_) {
				EXPECT_EQ(
					sizeOf(header()).y,
					editor::ui::editorTokens.size.sectionMarginTop + 7.F + 20.F + 7.F + headGap_
				);
				// the ring is drawn 3 px outside the surface; a scroll box clips at the header's top
				EXPECT_EQ(offsetOf(surface).y - offsetOf(header()).y, editor::ui::editorTokens.size.sectionMarginTop);
				EXPECT_EQ(offsetOf(surface).x, offsetOf(section).x + 6.F);
				EXPECT_EQ(sizeOf(surface).x, sizeOf(section).x - 12.F);
				EXPECT_EQ(offsetOf(slot).x, offsetOf(surface).x + 6.F);
				EXPECT_EQ(sizeOf(slot).x, 12.F);
				EXPECT_EQ(offsetOf(icon).x, offsetOf(slot).x + 12.F + 6.F);
				EXPECT_EQ(
					offsetOf(icon).y,
					offsetOf(header()).y + editor::ui::editorTokens.size.sectionMarginTop + 7.F
				);
				EXPECT_EQ(center(slot).y, center(icon).y);
				EXPECT_EQ(center(title).y, center(icon).y);
				EXPECT_EQ(offsetOf(title).x, offsetOf(icon).x + 10.F + 6.F);

				const auto line = partOf(partOf(section, 2), 1);
				EXPECT_EQ(offsetOf(advanced).y, offsetOf(line).y + 1.F);
				EXPECT_EQ(sizeOf(line).x, sizeOf(section).x);
				EXPECT_EQ(sizeOf(line).y, 1.F);
			};

			check(4.F);
			EXPECT_EQ(offsetOf(partOf(section, 2)).y, offsetOf(field).y + sizeOf(field).y);
			hover(header());
			router().focus(window, header());
			tick();
			check(4.F);
			section->collapse();
			tick();
			// The height a closed section had before the gap
			check(0.F);
			EXPECT_EQ(offsetOf(partOf(partOf(section, 2), 1)).y, offsetOf(header()).y + sizeOf(header()).y + 12.F);

			const auto fold = partOf(advanced, 0);
			const auto foldSurface = partOf(fold, 0);
			EXPECT_EQ(sizeOf(fold).y, 6.F + 4.F + sizeOf(partOf(rowOf(advanced), 2)).y + 4.F + 3.F);
			EXPECT_EQ(offsetOf(foldSurface).x, offsetOf(advanced).x + 12.F);
			EXPECT_EQ(offsetOf(foldSurface).y, offsetOf(advanced).y + 6.F);
			EXPECT_EQ(sizeOf(foldSurface).x, sizeOf(advanced).x - 24.F);
			EXPECT_EQ(offsetOf(partOf(rowOf(advanced), 0)).x, offsetOf(foldSurface).x + 8.F);
		}

		TEST_F(Section, TheFocusRingIsNotClippedByTheFold) {
			const auto probe = make_sptr<ScissorProbe>();
			section->setContent(clone(probe));
			tick();
			ReflowCommandBuffer buffer {};
			section->render(&buffer);
			EXPECT_FALSE(probe->clipped);
		}

		TEST_F(Section, TheFocusRingOfTheLastFoldIsNotCut) {
			// as in the gallery: the fold ends a section's rows, inside a scroll box
			const auto scroll = make_sptr<uikit::VScrollBox>();
			scroll->set<attr::BoxLayout::widthGrow>(1.F);
			scroll->set<attr::BoxLayout::heightGrow>(1.F);
			Cast<uikit::VerticalLayout>(section->parent())->addChild(scroll);
			const auto spacer = make_sptr<uikit::Paint>();
			const auto last = eui::makeSection("Rendering", spacer);
			scroll->addChild(last);

			auto& box = spacer->getLayoutAttributes();
			for (const auto height : { 20.F, 20.25F, 20.5F }) {
				box.update<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, height });
				box.update<attr::BoxLayout::maxHeight>({ ReflowUnitType::eAbsolute, height });

				auto body = make_sptr<uikit::VerticalLayout>();
				body->set<attr::BoxLayout::widthGrow>(1.F);
				const auto fold = eui::makeAdvancedFold(2u, "Mobility, tags");
				fold->setContent(uikit::makeInputFloat());
				body->addChild(fold);
				last->setContent(clone(body));

				for (const auto closed : { true, false }) {
					SCOPED_TRACE(std::format("height {}, closed {}", height, closed));
					fold->setCollapsed(closed);
					router().focus(window, partOf(fold, 0));
					tick();

					ReflowCommandBuffer buffer {};
					scroll->render(&buffer);
					const auto surface = partOf(partOf(fold, 0), 0);
					const auto bottom = offsetOf(surface).y + sizeOf(surface).y;
					const auto ring = drawnBottoms(buffer, bottom, bottom + 3.F);
					EXPECT_NEAR(ring.x, bottom + 3.F, 0.01F);
					EXPECT_NEAR(ring.y, bottom + 3.F, 0.01F);
				}
			}

			// A closed section has no space below its header's surface within the head
			last->collapse();
			router().focus(window, partOf(last, 0));
			tick();

			ReflowCommandBuffer buffer {};
			scroll->render(&buffer);
			const auto surface = partOf(partOf(last, 0), 0);
			const auto bottom = offsetOf(surface).y + sizeOf(surface).y;
			const auto ring = drawnBottoms(buffer, bottom, bottom + 3.F);
			EXPECT_NEAR(ring.x, bottom + 3.F, 0.01F);
			EXPECT_NEAR(ring.y, bottom + 3.F, 0.01F);
		}

		TEST_F(Section, SettingTheSameWidgetKeepsItsParent) {
			const auto head = header();
			const auto footer = partOf(section, 2);

			section->setHeader(clone(head));
			section->setContent(clone(field));
			section->setFooter(clone(footer));

			EXPECT_EQ(head->parent(), section);
			EXPECT_EQ(field->parent(), section);
			EXPECT_EQ(footer->parent(), section);

			mouse(head, 1u, true);
			mouse(head, 1u, false);

			EXPECT_TRUE(section->isCollapsed());
		}

		TEST_F(Section, ReplacingTheContentSettlesItAndMovesFocus) {
			router().focus(window, field);
			field->setEditText("4");

			section->setContent(make_sptr<uikit::Paint>());

			EXPECT_EQ(field->value(), 4.);
			EXPECT_FALSE(field->isDirty());
			EXPECT_EQ(window->getFocusTarget(), header());
		}

		TEST_F(Section, ToggleHandlerMayReplaceItself) {
			auto alive = false;
			section->onToggle = [this, &alive, held = std::make_shared<int>()](const bool) {
				const auto watch = std::weak_ptr<int> { held };
				auto* const out = &alive;
				section->onToggle = nullptr;
				*out = not watch.expired();
			};

			mouse(header(), 1u, true);
			mouse(header(), 1u, false);

			EXPECT_TRUE(alive);
		}

		TEST_F(Section, ToggleHandlerMayDropTheFold) {
			auto alive = false;
			const auto watch = std::weak_ptr<eui::Collapse> { section };
			section->onToggle = [this, &alive, &watch](const bool) {
				auto* const out = &alive;
				const auto* const seen = &watch;
				Cast<uikit::VerticalLayout>(section->parent())->removeChild(section);
				section.reset();
				*out = not seen->expired();
			};
			const auto head = header();
			mouse(head, 1u, true);
			mouse(head, 1u, false);
			EXPECT_TRUE(alive);
		}

		TEST_F(Section, ReleaseElsewhereForgetsTheHeaderPress) {
			mouse(header(), 1u, true);
			mouse(after, 1u, false);
			mouse(header(), 1u, false);

			EXPECT_FALSE(section->isCollapsed());
			EXPECT_TRUE(toggles.empty());
		}

		TEST_F(Section, ClosingByClickSettlesTypedTextAndMovesFocus) {
			router().focus(window, field);
			field->setEditText("4");

			mouse(header(), 1u, true);
			mouse(header(), 1u, false);

			EXPECT_TRUE(section->isCollapsed());
			EXPECT_EQ(field->value(), 4.);
			EXPECT_FALSE(field->isDirty());
			EXPECT_EQ(window->getFocusTarget(), header());
		}

		TEST_F(Section, ACommitWhileClosingMayRemoveTheSection) {
			auto alive = false;
			const auto watch = std::weak_ptr<eui::Collapse> { section };
			::hg::discard = field->onInputChange(
				[this, &alive, &watch](const auto&) {
					if (section == nullptr) {
						return EventResponse::eConsumed;
					}

					Cast<uikit::VerticalLayout>(section->parent())->removeChild(section);
					section.reset();
					alive = not watch.expired();
					return EventResponse::eConsumed;
				}
			);
			field->setEditText("4");

			section->collapse();

			EXPECT_TRUE(alive);
			EXPECT_TRUE(watch.expired());
		}

		TEST_F(Section, AReplacedOrClearedFooterIsDetached) {
			const auto first = partOf(section, 2);
			const auto next = make_sptr<uikit::Paint>();

			section->setFooter(clone(next));

			EXPECT_EQ(first->parent(), nullptr);
			EXPECT_EQ(next->parent(), section);

			section->setFooter(nullptr);

			EXPECT_EQ(next->parent(), nullptr);
		}

		TEST_F(Section, ClearedContentIsDetached) {
			section->setContent(nullptr);

			EXPECT_EQ(field->parent(), nullptr);
			EXPECT_NE(partOf(section, 1), field);
		}

		TEST_F(Section, ANullOrReplacedHeaderNoLongerToggles) {
			const auto first = Cast<eui::FoldHeader>(header());

			section->setHeader(nullptr);

			EXPECT_FALSE(static_cast<bool>(first->onClick));

			section->setHeader(clone(first));
			const auto other = make_sptr<uikit::Paint>();
			section->setHeader(clone(other));

			EXPECT_FALSE(static_cast<bool>(first->onClick));
			EXPECT_EQ(first->parent(), nullptr);
		}

		TEST_F(Section, ABindingInAClosedBodyWaitsForTheFoldToOpen) {
			window->setBindingScheduler(&scheduler);
			Signal<f64> signal { 1. };
			bindSlot<attr::InputData::value>(*field, signal.source());
			const auto start = std::chrono::steady_clock::now();
			::hg::discard = scheduler.tick(start);
			ASSERT_EQ(field->value(), 1.);

			section->collapse();
			signal.set(2.);
			::hg::discard = scheduler.tick(start + std::chrono::seconds { 1 });
			EXPECT_EQ(field->value(), 1.);

			section->expand();
			::hg::discard = scheduler.tick(start + std::chrono::seconds { 2 });
			EXPECT_EQ(field->value(), 2.);
		}

		TEST_F(Section, ACommitWhileClosingMayOpenTheFoldAgain) {
			router().focus(window, field);
			::hg::discard = field->onInputChange(
				[this](const auto&) {
					section->expand();
					return EventResponse::eConsumed;
				}
			);
			field->setEditText("4");

			section->collapse();

			EXPECT_FALSE(section->isCollapsed());
			EXPECT_TRUE(field->state().isVisible());
			EXPECT_EQ(window->getFocusTarget(), field);
		}

		TEST_F(Section, ABlurWhileClosingMayOpenTheFoldAgain) {
			const auto probe = make_sptr<BlurProbe>();
			section->setContent(clone(probe));
			tick();
			router().focus(window, probe);
			probe->hook = [this] { section->expand(); };

			section->collapse();

			EXPECT_FALSE(section->isCollapsed());
			EXPECT_TRUE(probe->state().isVisible());
		}

		TEST_F(Section, ContentReplacedWhileClosingKeepsTheOldBodyVisible) {
			const auto next = make_sptr<uikit::Paint>();
			auto done = false;
			::hg::discard = field->onInputChange(
				[this, &next, &done](const auto&) {
					if (not std::exchange(done, true)) {
						section->setContent(clone(next));
					}
					return EventResponse::eConsumed;
				}
			);
			field->setEditText("4");

			section->collapse();

			EXPECT_EQ(partOf(section, 1), next);
			EXPECT_FALSE(next->state().isVisible());
			// Detached by the listener, so this fold must not hide it any more
			EXPECT_TRUE(field->state().isVisible());
		}

		TEST_F(Section, ContentSetByACommitWinsOverTheOuterOne) {
			const auto inner = make_sptr<uikit::Paint>();
			const auto outer = make_sptr<uikit::Paint>();
			auto done = false;
			::hg::discard = field->onInputChange(
				[this, &inner, &done](const auto&) {
					if (not std::exchange(done, true)) {
						section->setContent(clone(inner));
					}
					return EventResponse::eConsumed;
				}
			);
			field->setEditText("4");

			section->setContent(clone(outer));

			EXPECT_EQ(partOf(section, 1), inner);
			EXPECT_EQ(inner->parent(), section);
			EXPECT_EQ(outer->parent(), nullptr);
		}

		TEST_F(Section, ContentSetAgainByACommitKeepsItsParent) {
			const auto next = make_sptr<uikit::Paint>();
			auto done = false;
			::hg::discard = field->onInputChange(
				[this, &next, &done](const auto&) {
					if (not std::exchange(done, true)) {
						section->setContent(clone(next));
					}
					return EventResponse::eConsumed;
				}
			);
			field->setEditText("4");

			section->setContent(clone(next));

			EXPECT_EQ(partOf(section, 1), next);
			EXPECT_EQ(next->parent(), section);
		}

		TEST_F(Section, ChevronHasItsWholeSlot) {
			for (const auto& fold : { section, advanced }) {
				const auto slot = partOf(rowOf(fold), 0);
				const auto chevron = Cast<uikit::Text>(partOf(slot, 0));
				const auto& pad = chevron->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
				EXPECT_EQ(sizeOf(slot).x - pad.x - pad.z, editor::ui::editorTokens.size.foldChevron);
			}
		}
	}

	/**/

	namespace {
		[[nodiscard]] sptr<Widget> partOf(ref<const sptr<Widget>> widget_, const u32 idx_) {
			const auto children = widget_->children();
			if (children == nullptr || children->size() <= idx_) {
				return make_sptr<uikit::Paint>();
			}

			return *(children->begin() + idx_);
		}

		[[nodiscard]] sptr<Widget> rowOf(ref<const sptr<Widget>> fold_) {
			return partOf(partOf(partOf(fold_, 0), 1), 0);
		}

		[[nodiscard]] std::string chevronOf(ref<const sptr<Widget>> fold_) {
			const auto text = partOf(partOf(rowOf(fold_), 0), 0);
			return Cast<uikit::Text>(text)->getText();
		}

		math::vec2 drawnBottoms(ref<const ReflowCommandBuffer> buffer_, const f32 from_, const f32 to_) {
			auto result = math::vec2 { from_ };
			for (const auto* capture : { &buffer_._opaque, &buffer_._alpha }) {
				for (const auto& span : capture->scissorSpan) {
					const auto& scissor = buffer_._scissors[span.idx];
					for (auto i = span.first; i < span.last; ++i) {
						const auto y = capture->vertices[capture->indices[i]].position.y;
						if (y > from_ && y <= to_ + 0.01F) {
							result.x = std::max(result.x, y);
							result.y = std::max(result.y, std::min(y, scissor.offsetY + scissor.height));
						}
					}
				}
			}

			return result;
		}
	}
}
