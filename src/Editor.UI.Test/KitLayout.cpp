#include "pch.h"

/**/

#include <Editor.UI.Panel/Kit/KitGalleryPanel.hpp>
#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Reflow.Uikit/Molecule/Layout/Stack.hpp>

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		struct KitLayout :
			public testing::Test {
			ReflowState state;
			LayoutContext ctx {
				.localOffset = math::vec2 { 0.F },
				.localSize = math::vec2 { 40.F, 120.F },
				.localScale = 1.F
			};

			void mount(ref<const sptr<Widget>> content_) {
				auto themes = Vector<theming::Theme> {};
				themes.emplace_back(editor::ui::makeEditorTheme({}));

				auto provider = make_sptr<uikit::ThemeProvider>();
				provider->setChild(content_);
				provider->setProviderThemes(::hg::move(themes));
				provider->cascadeContextChange(false);

				ReflowEngine::tick(state, provider, clone(ctx));
			}

			static bool hasState(const sptr<Widget>& widget_, const InteractiveStateFlagBits state_) {
				return widget_->styleStates() & state_;
			}

			static void expectStates(const sptr<Widget>& widget_, const std::initializer_list<InteractiveStateFlagBits> expected_) {
				using enum InteractiveStateFlagBits;
				for (const auto bit : { eFocus, eHover, ePress, eDisable }) {
					EXPECT_EQ(hasState(widget_, bit), std::ranges::contains(expected_, bit)) << widget_->getTag();
				}
			}

			static bool isLabelStack(const sptr<Widget>& widget_) {
				using Names = uikit::UikitComponentNames;
				constexpr auto components = std::array {
					Names::chip, Names::badge, Names::badgeBad, Names::badgeWarn, Names::badgeOk, Names::badgeInfo, Names::kbd
				};

				const auto kids = widget_->children();
				if (std::dynamic_pointer_cast<uikit::Stack>(widget_) == nullptr || not kids) {
					return false;
				}

				return std::ranges::any_of(
					*kids,
					[&](const auto& child_) {
						const auto surface = std::dynamic_pointer_cast<uikit::Surface>(child_);
						return surface != nullptr && std::ranges::contains(components, StringView { surface->component });
					}
				);
			}

			template <typename Widget_>
			static Vector<Vector<sptr<Widget>>> rowsOf(ref<const Vector<sptr<Widget>>> all_) {
				auto rows = Vector<Vector<sptr<Widget>>> {};
				for (const auto& widget : all_) {
					const auto kids = widget->children();
					if (std::dynamic_pointer_cast<uikit::HorizontalLayout>(widget) == nullptr || not kids || kids->empty()) {
						continue;
					}

					const auto onlyWanted = std::ranges::all_of(
						*kids,
						[](const auto& c_) { return std::dynamic_pointer_cast<Widget_>(c_) != nullptr; }
					);
					if (onlyWanted) {
						rows.emplace_back(kids->begin(), kids->end());
					}
				}

				return rows;
			}

			template <typename Widget_>
			static bool expectNoShrink(const sptr<Widget>& widget_) {
				const auto typed = std::dynamic_pointer_cast<Widget_>(widget_);
				if (typed == nullptr) {
					return false;
				}

				const auto& attrs = typed->getLayoutAttributes();
				if constexpr (requires { attrs.template valueOf<attr::BoxLayout::widthShrink>(); }) {
					EXPECT_FLOAT_EQ(attrs.template valueOf<attr::BoxLayout::widthShrink>(), 0.F) << widget_->getTag();
				} else {
					EXPECT_FLOAT_EQ(attrs.template get<attr::BoxLayout::widthShrink>(), 0.F) << widget_->getTag();
				}

				return true;
			}

			static void collect(ref<const sptr<Widget>> widget_, ref<Vector<sptr<Widget>>> out_) {
				out_.push_back(widget_);

				const auto kids = widget_->children();
				if (not kids) {
					return;
				}

				for (const auto& child : *kids) {
					collect(child, out_);
				}
			}

			template <typename Widget_>
			static size_t count(ref<const Vector<sptr<Widget>>> widgets_) {
				return std::ranges::count_if(widgets_, [](const auto& w_) { return std::dynamic_pointer_cast<Widget_>(w_) != nullptr; });
			}

			static size_t countSurfaces(ref<const Vector<sptr<Widget>>> widgets_, const std::initializer_list<StringView> components_) {
				return std::ranges::count_if(
					widgets_,
					[&](const auto& w_) {
						const auto surface = std::dynamic_pointer_cast<uikit::Surface>(w_);
						return surface != nullptr && std::ranges::contains(components_, StringView { surface->component });
					}
				);
			}
		};
	}

	TEST_F(KitLayout, ButtonKeepsHeightAndDoesNotShrink) {
		auto row = make_sptr<uikit::HorizontalLayout>();
		auto regular = uikit::makeKitButton(uikit::KitButtonOptions { .label = "A long label which cannot fit" });
		auto small = uikit::makeKitButton(
			uikit::KitButtonOptions { .size = uikit::ButtonSize::eSmall, .label = "A long label which cannot fit" }
		);
		row->addChild(regular);
		row->addChild(small);

		mount(row);

		EXPECT_FLOAT_EQ(regular->getLayoutState().layoutSize.y, 28.F);
		EXPECT_FLOAT_EQ(small->getLayoutState().layoutSize.y, 24.F);
		EXPECT_FLOAT_EQ(regular->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
		EXPECT_FLOAT_EQ(small->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);

		/* Unit tests run without a font, so the attributes are the only net for the label and the pinned surface. */
		for (const auto& [button, height] : { std::pair { regular, 28.F }, std::pair { small, 24.F } }) {
			const auto& parts = *button->children();
			const auto surface = std::dynamic_pointer_cast<uikit::Surface>(parts[0]);
			ASSERT_NE(surface, nullptr);
			EXPECT_FLOAT_EQ(surface->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, height);
			EXPECT_FLOAT_EQ(surface->getLayoutAttributes().valueOf<attr::BoxLayout::maxHeight>().value, height);

			const auto contentRow = parts[1];
			const auto label = std::dynamic_pointer_cast<uikit::Text>((*contentRow->children())[1]);
			ASSERT_NE(label, nullptr);
			EXPECT_EQ(label->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
			EXPECT_FLOAT_EQ(label->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
		}
	}

	TEST_F(KitLayout, ButtonIconSitsBetweenThemedPaddingAndGap) {
		auto button = uikit::makeKitButton(
			uikit::KitButtonOptions { .label = "A", .icon = make_sptr<uikit::Surface>() }
		);
		auto row = make_sptr<uikit::HorizontalLayout>();
		row->addChild(button);

		mount(row);

		const auto& content = *(*button->children())[1]->children();
		ASSERT_EQ(content.size(), 5uz);

		const auto widthOf = [&](const std::size_t idx_) {
			const auto item = std::dynamic_pointer_cast<uikit::Surface>(content[idx_]);
			return item->getLayoutAttributes().valueOf<attr::BoxLayout::minWidth>().value;
		};
		EXPECT_FLOAT_EQ(widthOf(0uz), editor::ui::editorTokens.size.buttonPad);
		EXPECT_FLOAT_EQ(widthOf(2uz), editor::ui::editorTokens.size.buttonIconGap);
		EXPECT_FLOAT_EQ(widthOf(4uz), editor::ui::editorTokens.size.buttonPad);
	}

	TEST_F(KitLayout, LabelsKeepTheirSize) {
		ctx.localSize = math::vec2 { 10.F, 120.F };

		auto row = make_sptr<uikit::HorizontalLayout>();
		auto chip = uikit::makeChip("A chip which cannot fit", true);
		auto kbd = uikit::makeKbd("Ctrl K");
		auto badge = uikit::makeBadge("warn", uikit::Tone::eWarn);
		auto dot = uikit::makeDot(uikit::Tone::eOk);
		row->addChild(chip);
		row->addChild(kbd);
		row->addChild(badge);
		row->addChild(dot);

		mount(row);

		EXPECT_FLOAT_EQ(chip->getLayoutState().layoutSize.y, 22.F);
		EXPECT_FLOAT_EQ(dot->getLayoutState().layoutSize.x, 6.F);
		EXPECT_FLOAT_EQ(dot->getLayoutState().layoutSize.y, 6.F);
		EXPECT_FLOAT_EQ(dot->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);

		/* Unit tests run without a font, so the attributes are the only net for the label text. */
		for (const auto& stack : { chip, kbd, badge }) {
			EXPECT_FLOAT_EQ(stack->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);

			const auto label = std::dynamic_pointer_cast<uikit::Text>((*stack->children())[1]);
			ASSERT_NE(label, nullptr);
			EXPECT_NE(label->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eWrap);
			EXPECT_FLOAT_EQ(label->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
		}

		const auto chipSurface = std::dynamic_pointer_cast<uikit::Surface>((*chip->children())[0]);
		ASSERT_NE(chipSurface, nullptr);
		EXPECT_FLOAT_EQ(chipSurface->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, 22.F);
		EXPECT_FLOAT_EQ(chipSurface->getLayoutAttributes().valueOf<attr::BoxLayout::maxHeight>().value, 22.F);
	}

	TEST_F(KitLayout, NoticeWrapsItsText) {
		auto notice = uikit::makeNotice("A notice text which is far too long for one line", uikit::Tone::eWarn);

		mount(notice);

		const auto column = std::dynamic_pointer_cast<uikit::VerticalLayout>((*notice->children())[1]);
		ASSERT_NE(column, nullptr);
		const auto row = std::dynamic_pointer_cast<uikit::HorizontalLayout>((*column->children())[1]);
		ASSERT_NE(row, nullptr);
		const auto label = std::dynamic_pointer_cast<uikit::Text>((*row->children())[1]);
		ASSERT_NE(label, nullptr);
		EXPECT_EQ(label->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eWrap);
		EXPECT_FLOAT_EQ(label->getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(), 1.F);
		EXPECT_NE(label->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);

		EXPECT_FLOAT_EQ(notice->getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(), 1.F);
		EXPECT_FLOAT_EQ(column->getLayoutAttributes().get<attr::BoxLayout::widthGrow>(), 1.F);
		EXPECT_FLOAT_EQ(row->getLayoutAttributes().get<attr::BoxLayout::widthGrow>(), 1.F);

		const auto expectAutoHeight = [](const auto& part_) {
			EXPECT_EQ(part_->getLayoutAttributes().template valueOf<attr::BoxLayout::maxHeight>().type, ReflowUnitType::eAuto);
		};
		expectAutoHeight(notice);
		expectAutoHeight(label);

		EXPECT_FLOAT_EQ(notice->getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>(), 0.F);
	}

	TEST_F(KitLayout, NoticeIconSitsBetweenThemedPaddingAndGap) {
		const auto& t = editor::ui::editorTokens;
		auto icon = make_sptr<uikit::Surface>();
		auto notice = uikit::makeNotice("Text", uikit::Tone::eInfo, icon);

		mount(notice);

		const auto column = std::dynamic_pointer_cast<uikit::VerticalLayout>((*notice->children())[1]);
		ASSERT_NE(column, nullptr);
		const auto& rows = *column->children();
		ASSERT_EQ(rows.size(), 3uz);
		const auto spacerOf = [](const SharedPtr<Widget>& widget_) {
			return std::dynamic_pointer_cast<uikit::Surface>(widget_);
		};
		EXPECT_FLOAT_EQ(spacerOf(rows[0])->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, t.size.noticePadY);
		EXPECT_FLOAT_EQ(spacerOf(rows[2])->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, t.size.noticePadY);

		const auto& parts = *rows[1]->children();
		ASSERT_EQ(parts.size(), 5uz);
		EXPECT_EQ(parts[1], icon);
		EXPECT_NE(std::dynamic_pointer_cast<uikit::Text>(parts[3]), nullptr);
		const auto widthOf = [&](const std::size_t index_) {
			return spacerOf(parts[index_])->getLayoutAttributes().valueOf<attr::BoxLayout::minWidth>().value;
		};
		EXPECT_FLOAT_EQ(widthOf(0uz), t.size.noticePadX);
		EXPECT_FLOAT_EQ(widthOf(2uz), t.size.noticeIconGap);
		EXPECT_FLOAT_EQ(widthOf(4uz), t.size.noticePadX);
	}

	TEST_F(KitLayout, SegmentItemsShareWidthEqually) {
		const auto& t = editor::ui::editorTokens;

		for (const auto width : { 300.F, 120.F }) {
			ctx.localSize = math::vec2 { width, 120.F };
			auto group = uikit::makeSegmentGroup(Vector<String> { "Local", "World", "Parent" });

			mount(group);

			const auto row = std::dynamic_pointer_cast<uikit::HorizontalLayout>((*group->children())[1]);
			ASSERT_NE(row, nullptr);
			const auto& parts = *row->children();
			ASSERT_EQ(parts.size(), 7uz);

			auto sum = 0.F;
			for (const auto index : { 1uz, 3uz, 5uz }) {
				const auto& state = parts[index]->getLayoutState();
				EXPECT_FLOAT_EQ(state.layoutSize.x, parts[1]->getLayoutState().layoutSize.x);
				EXPECT_FLOAT_EQ(state.layoutSize.y, t.size.control - 2.F * (t.size.segmentPad + t.size.border));
				sum += state.layoutSize.x;

				const auto item = std::dynamic_pointer_cast<uikit::Stack>(parts[index]);
				ASSERT_NE(item, nullptr);
				const auto& attrs = item->getLayoutAttributes();
				EXPECT_FLOAT_EQ(attrs.valueOf<attr::BoxLayout::widthGrow>(), 1.F);
				EXPECT_FLOAT_EQ(attrs.valueOf<attr::BoxLayout::widthShrink>(), 1.F);
				EXPECT_FLOAT_EQ(attrs.valueOf<attr::BoxLayout::minWidth>().value, 0.F);
				EXPECT_EQ(attrs.valueOf<attr::BoxLayout::minWidth>().type, ReflowUnitType::eAbsolute);

				const auto text = std::dynamic_pointer_cast<uikit::Text>((*item->children())[1]);
				ASSERT_NE(text, nullptr);
				EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
				EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>(), 1uL);
				EXPECT_FLOAT_EQ(text->getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(), 1.F);
			}

			const auto inset = 2.F * (t.size.segmentPad + t.size.border);
			EXPECT_FLOAT_EQ(sum + 2.F * t.size.segmentGap + inset, width);
			EXPECT_FLOAT_EQ(group->getLayoutState().layoutSize.x, width);
		}
	}

	TEST_F(KitLayout, CheckboxAndToggleKeepSize) {
		const auto& t = editor::ui::editorTokens;

		const auto labelOf = [](ref<const sptr<uikit::Checkbox>> checkbox_) {
			return std::dynamic_pointer_cast<uikit::Text>((*checkbox_->children())[2]);
		};

		// A 4 px parent presses every part to shrink; a 400 px parent with a growing sibling presses every part to grow.
		for (const auto width : { 4.F, 400.F }) {
			ctx.localSize = math::vec2 { width, 120.F };
			auto row = make_sptr<uikit::HorizontalLayout>();
			row->set<attr::BoxLayout::widthGrow>(1.F);
			row->set<attr::BoxLayout::heightGrow>(1.F);

			const auto lamp = uikit::makeCheckbox(uikit::CheckboxStyle::eLamp, "A long label which cannot fit");
			const auto tick = uikit::makeCheckbox(uikit::CheckboxStyle::eTick, "A long label which cannot fit");
			const auto shortLamp = uikit::makeCheckbox(uikit::CheckboxStyle::eLamp, "A");
			const auto toggle = uikit::makeToggle();
			const auto onToggle = uikit::makeToggle(true);
			auto filler = make_sptr<uikit::Surface>();
			filler->set<attr::BoxLayout::widthGrow>(1.F);
			filler->set<attr::BoxLayout::heightGrow>(1.F);

			for (const auto& child : std::initializer_list<sptr<Widget>> { lamp, tick, shortLamp, toggle, onToggle, filler }) {
				row->addChild(child);
			}

			mount(row);

			for (const auto& checkbox : { lamp, tick }) {
				const auto host = std::dynamic_pointer_cast<uikit::Stack>((*checkbox->children())[0]);
				ASSERT_NE(host, nullptr);
				EXPECT_FLOAT_EQ(host->getLayoutState().layoutSize.x, t.size.checkbox + 2.F * t.size.checkboxRingSpace);
				EXPECT_FLOAT_EQ(host->getLayoutAttributes().valueOf<attr::BoxLayout::padding>().x, t.size.checkboxRingSpace);
				const auto& box = (*host->children())[0]->getLayoutState().layoutSize;
				EXPECT_FLOAT_EQ(box.x, t.size.checkbox);
				EXPECT_FLOAT_EQ(box.y, t.size.checkbox);
				EXPECT_FLOAT_EQ(checkbox->getLayoutAttributes().get<attr::BoxLayout::widthShrink>(), 0.F);
				EXPECT_FLOAT_EQ(checkbox->getLayoutAttributes().get<attr::BoxLayout::heightShrink>(), 0.F);
				EXPECT_FLOAT_EQ(checkbox->getLayoutAttributes().get<attr::BoxLayout::widthGrow>(), 0.F);
				EXPECT_FLOAT_EQ(checkbox->getLayoutAttributes().get<attr::BoxLayout::heightGrow>(), 0.F);

				const auto label = labelOf(checkbox);
				ASSERT_NE(label, nullptr);
				EXPECT_EQ(label->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
				EXPECT_FLOAT_EQ(label->getLayoutState().layoutSize.y, labelOf(shortLamp)->getLayoutState().layoutSize.y);
			}

			for (const auto& toggleWidget : { toggle, onToggle }) {
				EXPECT_FLOAT_EQ(toggleWidget->getLayoutState().layoutSize.x, t.size.toggleWidth + 2.F * t.size.toggleHalo);
				EXPECT_FLOAT_EQ(toggleWidget->getLayoutState().layoutSize.y, t.size.toggleHeight + 2.F * t.size.toggleHalo);
				EXPECT_FLOAT_EQ(toggleWidget->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
				EXPECT_FLOAT_EQ(toggleWidget->getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>(), 0.F);
				EXPECT_FLOAT_EQ(toggleWidget->getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(), 0.F);
				EXPECT_FLOAT_EQ(toggleWidget->getLayoutAttributes().valueOf<attr::BoxLayout::heightGrow>(), 0.F);
			}

			const auto trackRowOf = [](ref<const sptr<uikit::Toggle>> widget_) {
				return std::dynamic_pointer_cast<uikit::HorizontalLayout>((*widget_->children())[1]);
			};
			const auto offRow = trackRowOf(toggle);
			const auto onRow = trackRowOf(onToggle);
			ASSERT_NE(offRow, nullptr);
			ASSERT_NE(onRow, nullptr);

			const auto offX = (*offRow->children())[1]->getLayoutState().layoutOffset.x - toggle->getLayoutState().layoutOffset.x;
			const auto onX = (*onRow->children())[1]->getLayoutState().layoutOffset.x - onToggle->getLayoutState().layoutOffset.x;
			EXPECT_FLOAT_EQ(offX, t.size.toggleHalo + t.size.togglePad);
			EXPECT_FLOAT_EQ(onX, t.size.toggleHalo + t.size.toggleWidth - t.size.togglePad - t.size.toggleKnob);
		}
	}

	TEST_F(KitLayout, GalleryBuildsEveryPrimitive) {
		using enum InteractiveStateFlagBits;
		using Names = uikit::UikitComponentNames;

		ctx.localSize = math::vec2 { 800.F, 600.F };

		auto service = uikit::TooltipService {};
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		mount(gallery);

		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		/* 4 variants x 2 sizes x 5 states, plus the live tooltip button. */
		EXPECT_EQ(count<uikit::ActionButton>(all), 41uz);
		EXPECT_EQ(count<uikit::SegmentGroup>(all), 3uz);
		EXPECT_EQ(count<uikit::Checkbox>(all), 30uz);
		EXPECT_EQ(count<uikit::Toggle>(all), 8uz);
		EXPECT_EQ(countSurfaces(all, { Names::chip }), 2uz);
		EXPECT_EQ(countSurfaces(all, { Names::badge, Names::badgeBad, Names::badgeWarn, Names::badgeOk, Names::badgeInfo }), 5uz);
		EXPECT_EQ(countSurfaces(all, { Names::dot, Names::dotOk, Names::dotWarn, Names::dotBad, Names::dotInfo }), 5uz);
		EXPECT_EQ(countSurfaces(all, { Names::noticeWarn, Names::noticeBad, Names::noticeInfo, Names::noticeGrey }), 4uz);
		EXPECT_EQ(countSurfaces(all, { Names::kbd }), 3uz);
		EXPECT_EQ(countSurfaces(all, { Names::tooltip }), 1uz);

		/* Forced states, in the order the gallery adds them. */
		const auto buttonRows = rowsOf<uikit::ActionButton>(all);
		ASSERT_EQ(buttonRows.size(), 8uz);
		for (const auto& row : buttonRows) {
			ASSERT_EQ(row.size(), 5uz);
			expectStates(row[0], {});
			expectStates(row[1], { eHover });
			expectStates(row[2], { ePress });
			expectStates(row[3], { eFocus });
			expectStates(row[4], { eDisable });
			EXPECT_FALSE(std::dynamic_pointer_cast<uikit::ActionButton>(row[4])->isEnabled());
		}

		const auto segmentRows = rowsOf<uikit::SegmentGroup>(all);
		ASSERT_EQ(segmentRows.size(), 1uz);
		ASSERT_EQ(segmentRows[0].size(), 3uz);
		expectStates(segmentRows[0][0], {});
		expectStates(segmentRows[0][1], { eFocus });
		expectStates(segmentRows[0][2], { eDisable });

		const auto checkRows = rowsOf<uikit::Checkbox>(all);
		ASSERT_EQ(checkRows.size(), 6uz);
		for (const auto& row : checkRows) {
			ASSERT_EQ(row.size(), 5uz);
			expectStates(row[0], {});
			expectStates(row[1], { eHover });
			expectStates(row[2], { ePress });
			expectStates(row[3], { eFocus });
			expectStates(row[4], { eDisable });
		}

		const auto toggleRows = rowsOf<uikit::Toggle>(all);
		ASSERT_EQ(toggleRows.size(), 2uz);
		for (const auto& row : toggleRows) {
			ASSERT_EQ(row.size(), 4uz);
			expectStates(row[0], {});
			expectStates(row[1], { eHover });
			expectStates(row[2], { eFocus });
			expectStates(row[3], { eDisable });
		}

		/* Every primitive lays out with a height, every row fits the panel. */
		for (const auto& widget : all) {
			const auto dots = std::array { Names::dot, Names::dotOk, Names::dotWarn, Names::dotBad, Names::dotInfo };
			const auto surface = std::dynamic_pointer_cast<uikit::Surface>(widget);
			const auto kids = widget->children();
			const auto hostsSurface = std::dynamic_pointer_cast<uikit::Stack>(widget) != nullptr && kids &&
				std::ranges::any_of(
					*kids,
					[](const auto& c_) {
						const auto s = std::dynamic_pointer_cast<uikit::Surface>(c_);
						return s != nullptr && (s->component.starts_with("notice") || s->component == Names::tooltip);
					}
				);

			const auto isPrimitive = std::dynamic_pointer_cast<uikit::ActionButton>(widget) != nullptr ||
				std::dynamic_pointer_cast<uikit::SegmentGroup>(widget) != nullptr ||
				std::dynamic_pointer_cast<uikit::Checkbox>(widget) != nullptr ||
				std::dynamic_pointer_cast<uikit::Toggle>(widget) != nullptr || isLabelStack(widget) || hostsSurface ||
				(surface != nullptr && std::ranges::contains(dots, StringView { surface->component }));

			if (isPrimitive) {
				EXPECT_GT(widget->getLayoutState().layoutSize.y, 0.F) << widget->getTag();
			}

			if (std::dynamic_pointer_cast<uikit::HorizontalLayout>(widget) != nullptr) {
				EXPECT_GT(widget->getLayoutState().layoutSize.y, 0.F);
				EXPECT_LE(widget->getLayoutState().layoutSize.x, 800.F);
			}
		}

		/* The unit tests run without a font: the attributes and the resolved wrap are the net for every control. */
		auto checkedRoots = 0uz;
		for (const auto& widget : all) {
			const auto isShrinkRoot = std::dynamic_pointer_cast<uikit::ActionButton>(widget) != nullptr ||
				std::dynamic_pointer_cast<uikit::Checkbox>(widget) != nullptr ||
				std::dynamic_pointer_cast<uikit::Toggle>(widget) != nullptr || isLabelStack(widget);
			if (not isShrinkRoot) {
				continue;
			}

			++checkedRoots;
			const auto checked = expectNoShrink<uikit::ActionButton>(widget) || expectNoShrink<uikit::Checkbox>(widget) ||
				expectNoShrink<uikit::Toggle>(widget) || expectNoShrink<uikit::Stack>(widget);
			EXPECT_TRUE(checked);

			auto subtree = Vector<sptr<Widget>> {};
			collect(widget, subtree);
			for (const auto& node : subtree) {
				const auto text = std::dynamic_pointer_cast<uikit::Text>(node);
				if (text != nullptr) {
					EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
				}
			}
		}

		/* 41 buttons, 30 checkboxes, 8 toggles, 2 chips, 5 badges and 3 kbds. */
		EXPECT_EQ(checkedRoots, 41uz + 30uz + 8uz + 2uz + 5uz + 3uz);
	}
}
