#include "pch.h"

/**/

#include <Editor.UI.Panel/Kit/KitGalleryPanel.hpp>
#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/FieldLabel.hpp>
#include <Engine.Reflow.Uikit/Molecule/Layout/Stack.hpp>

import Engine.Common;
import Engine.Reflect;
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

			sptr<uikit::ThemeProvider> mount(ref<const sptr<Widget>> content_) {
				auto themes = Vector<theming::Theme> {};
				themes.emplace_back(editor::ui::makeEditorTheme({}));

				auto provider = make_sptr<uikit::ThemeProvider>();
				provider->setChild(content_);
				provider->setProviderThemes(::hg::move(themes));
				provider->cascadeContextChange(false);

				ReflowEngine::tick(state, provider, clone(ctx));
				return provider;
			}

			// A root stretches to the viewport, so a field is measured inside a column as the shell places it.
			sptr<uikit::ThemeProvider> mountField(ref<const sptr<Widget>> field_) {
				auto column = make_sptr<uikit::VerticalLayout>();
				column->addChild(field_);
				return mount(column);
			}

			struct LabelledField {
				sptr<uikit::VerticalLayout> host;
				sptr<uikit::InputFloat> input;
				sptr<uikit::FieldLabel> label;
				sptr<uikit::ThemeProvider> provider;
			};

			// Label above a number input in their hover host; default 0 and unchanged. Without a font only a fixed width is real.
			LabelledField mountLabelled(const StringView title_, const f32 width_) {
				auto host = make_sptr<uikit::VerticalLayout>();
				host->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, width_ });
				host->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, width_ });

				auto input = uikit::makeInputFloat("m");
				input->setDefaultValue(SomeVal<f64>(0.));
				input->setValue(0.);

				auto label = uikit::makeFieldLabel(title_, input, host);
				label->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, width_ });
				label->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, width_ });
				// Stands in for the line height, which is what sizes the row with a font.
				label->labelText()->set<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, 13.F });
				host->addChild(label);
				host->addChild(input);

				auto provider = mountField(host);
				return LabelledField { host, input, label, provider };
			}

			struct FieldParts {
				sptr<uikit::Stack> host;
				sptr<Widget> well;
				Vector<sptr<Widget>> row;
			};

			template <typename Input_>
			static FieldParts fieldParts(ref<const sptr<Input_>> input_) {
				const auto host = input_->getContent();
				const auto row = (*host->children())[1]->children();
				return FieldParts { host, (*host->children())[0], Vector<sptr<Widget>> { row->begin(), row->end() } };
			}

			static bool hasClass(ref<const sptr<Widget>> widget_, const StringView name_) {
				return widget_->getStaticClassList().contains(name_);
			}

			static bool isSurfaceOf(ref<const sptr<Widget>> widget_, const StringView component_) {
				const auto surface = Cast<uikit::Surface>(widget_);
				return surface != nullptr && StringView { surface->component } == component_;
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
				if (Cast<uikit::Stack>(widget_) == nullptr || not kids) {
					return false;
				}

				return std::ranges::any_of(
					*kids,
					[&](const auto& child_) {
						const auto surface = Cast<uikit::Surface>(child_);
						return surface != nullptr && std::ranges::contains(components, StringView { surface->component });
					}
				);
			}

			template <typename Widget_>
			static Vector<Vector<sptr<Widget>>> rowsOf(ref<const Vector<sptr<Widget>>> all_) {
				auto rows = Vector<Vector<sptr<Widget>>> {};
				for (const auto& widget : all_) {
					const auto kids = widget->children();
					if (Cast<uikit::HorizontalLayout>(widget) == nullptr || not kids || kids->empty()) {
						continue;
					}

					const auto onlyWanted = std::ranges::all_of(
						*kids,
						[](const auto& c_) { return Cast<Widget_>(c_) != nullptr; }
					);
					if (onlyWanted) {
						rows.emplace_back(kids->begin(), kids->end());
					}
				}

				return rows;
			}

			template <typename Widget_>
			static bool expectNoShrink(const sptr<Widget>& widget_) {
				const auto typed = Cast<Widget_>(widget_);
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
				return std::ranges::count_if(widgets_, [](const auto& w_) { return Cast<Widget_>(w_) != nullptr; });
			}

			static size_t countSurfaces(ref<const Vector<sptr<Widget>>> widgets_, const std::initializer_list<StringView> components_) {
				return std::ranges::count_if(
					widgets_,
					[&](const auto& w_) {
						const auto surface = Cast<uikit::Surface>(w_);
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
			const auto surface = Cast<uikit::Surface>(parts[0]);
			ASSERT_NE(surface, nullptr);
			EXPECT_FLOAT_EQ(surface->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, height);
			EXPECT_FLOAT_EQ(surface->getLayoutAttributes().valueOf<attr::BoxLayout::maxHeight>().value, height);

			const auto contentRow = parts[1];
			const auto label = Cast<uikit::Text>((*contentRow->children())[1]);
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
			const auto item = Cast<uikit::Surface>(content[idx_]);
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

			const auto label = Cast<uikit::Text>((*stack->children())[1]);
			ASSERT_NE(label, nullptr);
			EXPECT_NE(label->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eWrap);
			EXPECT_FLOAT_EQ(label->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
		}

		const auto chipSurface = Cast<uikit::Surface>((*chip->children())[0]);
		ASSERT_NE(chipSurface, nullptr);
		EXPECT_FLOAT_EQ(chipSurface->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, 22.F);
		EXPECT_FLOAT_EQ(chipSurface->getLayoutAttributes().valueOf<attr::BoxLayout::maxHeight>().value, 22.F);
	}

	TEST_F(KitLayout, NoticeWrapsItsText) {
		auto notice = uikit::makeNotice("A notice text which is far too long for one line", uikit::Tone::eWarn);

		mount(notice);

		const auto column = Cast<uikit::VerticalLayout>((*notice->children())[1]);
		ASSERT_NE(column, nullptr);
		const auto row = Cast<uikit::HorizontalLayout>((*column->children())[1]);
		ASSERT_NE(row, nullptr);
		const auto label = Cast<uikit::Text>((*row->children())[1]);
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

		const auto column = Cast<uikit::VerticalLayout>((*notice->children())[1]);
		ASSERT_NE(column, nullptr);
		const auto& rows = *column->children();
		ASSERT_EQ(rows.size(), 3uz);
		const auto spacerOf = [](const SharedPtr<Widget>& widget_) {
			return Cast<uikit::Surface>(widget_);
		};
		EXPECT_FLOAT_EQ(spacerOf(rows[0])->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, t.size.noticePadY);
		EXPECT_FLOAT_EQ(spacerOf(rows[2])->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, t.size.noticePadY);

		const auto& parts = *rows[1]->children();
		ASSERT_EQ(parts.size(), 5uz);
		EXPECT_EQ(parts[1], icon);
		EXPECT_NE(Cast<uikit::Text>(parts[3]), nullptr);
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

			mountField(group);

			const auto row = Cast<uikit::HorizontalLayout>((*group->children())[1]);
			ASSERT_NE(row, nullptr);
			const auto& parts = *row->children();
			ASSERT_EQ(parts.size(), 7uz);

			auto sum = 0.F;
			for (const auto index : { 1uz, 3uz, 5uz }) {
				const auto& state = parts[index]->getLayoutState();
				EXPECT_FLOAT_EQ(state.layoutSize.x, parts[1]->getLayoutState().layoutSize.x);
				// the item spans the track, so the mixed line can sit on the track's bottom edge
				EXPECT_FLOAT_EQ(state.layoutSize.y, t.size.control);
				sum += state.layoutSize.x;

				const auto item = Cast<uikit::Stack>(parts[index]);
				ASSERT_NE(item, nullptr);
				const auto& attrs = item->getLayoutAttributes();
				EXPECT_FLOAT_EQ(attrs.valueOf<attr::BoxLayout::widthGrow>(), 1.F);
				EXPECT_FLOAT_EQ(attrs.valueOf<attr::BoxLayout::widthShrink>(), 1.F);
				EXPECT_FLOAT_EQ(attrs.valueOf<attr::BoxLayout::minWidth>().value, 0.F);
				EXPECT_EQ(attrs.valueOf<attr::BoxLayout::minWidth>().type, ReflowUnitType::eAbsolute);

				const auto text = Cast<uikit::Text>((*item->children())[1]);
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
			return Cast<uikit::Text>((*checkbox_->children())[2]);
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
				const auto host = Cast<uikit::Stack>((*checkbox->children())[0]);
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
				return Cast<uikit::HorizontalLayout>((*widget_->children())[1]);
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

		/* 4 variants x 2 sizes x 5 states, the live tooltip button and 3 reset buttons. */
		EXPECT_EQ(count<uikit::ActionButton>(all), 44uz);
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
			EXPECT_FALSE(Cast<uikit::ActionButton>(row[4])->isEnabled());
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

		/* 4 states, invalid, clamped, the scrub, the mixed and the changed sample. */
		EXPECT_EQ(count<uikit::InputFloat>(all), 9uz);
		EXPECT_EQ(count<uikit::InputText>(all), 3uz);

		/* Both mixed samples and the changed one have a default, so all three labels mark a change. */
		EXPECT_EQ(count<uikit::FieldLabel>(all), 3uz);
		for (const auto& widget : all) {
			if (const auto label = Cast<uikit::FieldLabel>(widget)) {
				EXPECT_TRUE(hasState(label->labelText(), eSelected));
				EXPECT_FLOAT_EQ(label->getLayoutState().layoutSize.x, label->labelText()->getText() == "Name" ? 120.F : 160.F);
			}
		}

		const auto fieldRows = rowsOf<uikit::InputFloat>(all);
		ASSERT_EQ(fieldRows.size(), 1uz);
		ASSERT_EQ(fieldRows[0].size(), 4uz);
		expectStates(fieldRows[0][0], {});
		expectStates(fieldRows[0][1], { eHover });
		expectStates(fieldRows[0][2], { eFocus });
		expectStates(fieldRows[0][3], { eDisable });

		auto invalidFields = 0uz;
		auto warningFields = 0uz;
		const auto expectField = [](const auto& field_, const f32 width_) {
			const auto host = field_->getContent();
			EXPECT_FLOAT_EQ(host->getLayoutState().layoutSize.y, 34.F);
			EXPECT_FLOAT_EQ(host->getLayoutState().layoutSize.x, width_);
			EXPECT_FLOAT_EQ(host->getLayoutAttributes().template valueOf<attr::BoxLayout::minWidth>().value, width_);
			EXPECT_FLOAT_EQ(host->getLayoutAttributes().template valueOf<attr::BoxLayout::maxWidth>().value, width_);
		};
		for (const auto& widget : all) {
			if (const auto number = Cast<uikit::InputFloat>(widget)) {
				expectField(number, 160.F);
				invalidFields += hasState(widget, eInvalid);
				warningFields += hasState(widget, eWarning);
				EXPECT_FALSE(hasState(widget, eDrag));

			} else if (const auto text = Cast<uikit::InputText>(widget)) {
				expectField(text, 120.F);
			}
		}

		EXPECT_EQ(invalidFields, 1uz);
		EXPECT_EQ(warningFields, 1uz);

		/* Every primitive lays out with a height, every row fits the panel. */
		// Without a font the reset glyph has no line height, so neither has the reset button around it.
		auto glyphSized = Vector<sptr<Widget>> {};
		for (const auto& widget : all) {
			if (const auto label = Cast<uikit::FieldLabel>(widget)) {
				glyphSized.push_back(label->resetButton());
				collect(label->resetButton(), glyphSized);
			}
		}

		for (const auto& widget : all) {
			const auto sized = not std::ranges::contains(glyphSized, widget);

			const auto dots = std::array { Names::dot, Names::dotOk, Names::dotWarn, Names::dotBad, Names::dotInfo };
			const auto surface = Cast<uikit::Surface>(widget);
			const auto kids = widget->children();
			const auto hostsSurface = Cast<uikit::Stack>(widget) != nullptr && kids &&
				std::ranges::any_of(
					*kids,
					[](const auto& c_) {
						const auto s = Cast<uikit::Surface>(c_);
						return s != nullptr && (s->component.starts_with("notice") || s->component == Names::tooltip);
					}
				);

			const auto isPrimitive = Cast<uikit::ActionButton>(widget) != nullptr ||
				Cast<uikit::SegmentGroup>(widget) != nullptr ||
				Cast<uikit::Checkbox>(widget) != nullptr ||
				Cast<uikit::Toggle>(widget) != nullptr || isLabelStack(widget) || hostsSurface ||
				(surface != nullptr && std::ranges::contains(dots, StringView { surface->component }));

			if (isPrimitive && sized) {
				EXPECT_GT(widget->getLayoutState().layoutSize.y, 0.F) << widget->getTag();
			}

			if (Cast<uikit::HorizontalLayout>(widget) != nullptr) {
				if (sized) {
					EXPECT_GT(widget->getLayoutState().layoutSize.y, 0.F);
				}

				EXPECT_LE(widget->getLayoutState().layoutSize.x, 800.F);
			}
		}

		/* The unit tests run without a font: the attributes and the resolved wrap are the net for every control. */
		auto checkedRoots = 0uz;
		for (const auto& widget : all) {
			const auto isShrinkRoot = Cast<uikit::ActionButton>(widget) != nullptr ||
				Cast<uikit::Checkbox>(widget) != nullptr ||
				Cast<uikit::Toggle>(widget) != nullptr || isLabelStack(widget);
			// Fields shrink by design, so they only join the wrap check.
			const auto isField = Cast<uikit::InputFloat>(widget) != nullptr ||
				Cast<uikit::InputText>(widget) != nullptr;
			if (not isShrinkRoot && not isField) {
				continue;
			}

			if (isShrinkRoot) {
				++checkedRoots;
				const auto checked = expectNoShrink<uikit::ActionButton>(widget) || expectNoShrink<uikit::Checkbox>(widget) ||
					expectNoShrink<uikit::Toggle>(widget) || expectNoShrink<uikit::Stack>(widget);
				EXPECT_TRUE(checked);
			}

			auto subtree = Vector<sptr<Widget>> {};
			collect(widget, subtree);
			for (const auto& node : subtree) {
				const auto text = Cast<uikit::Text>(node);
				if (text != nullptr) {
					EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
				}
			}
		}

		/* 44 buttons, 30 checkboxes, 8 toggles, 2 chips, 5 badges and 3 kbds. */
		EXPECT_EQ(checkedRoots, 44uz + 30uz + 8uz + 2uz + 5uz + 3uz);
	}

	TEST_F(KitLayout, FieldMessageStartsAtTheFieldBorder) {
		// arrange
		ctx.localSize = math::vec2 { 400.F, 200.F };
		const auto rejectedNumber = [] {
			auto number = uikit::makeInputFloat("m");
			number->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 1., 4. });
			number->setValue(2.);
			number->setEditText("9");
			number->updateValueAndValidity(true, true);
			return number;
		};
		const auto plain = rejectedNumber();
		const auto joined = rejectedNumber();
		const auto unit = uikit::makeUnitField(joined, uikit::makeInputDropdown(Vector<String> { "lux" }));
		const auto plainRow = uikit::makeFieldRow("Range"sv, plain);
		const auto unitRow = uikit::makeFieldRow("Range"sv, joined, unit);
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(plainRow);
		column->addChild(unitRow);

		// act
		const auto provider = mount(column);
		ReflowEngine::tick(state, provider, clone(ctx));

		// assert
		const auto textLeft = [](ref<const sptr<uikit::Text>> text_) {
			return text_->getLayoutState().layoutOffset.x +
				text_->getLayoutAttributes().valueOf<attr::BoxLayout::padding>().x;
		};
		ASSERT_FALSE(plain->message().empty());
		ASSERT_FALSE(joined->message().empty());
		EXPECT_FLOAT_EQ(textLeft(plainRow->messageText()), fieldParts(plain).well->getLayoutState().layoutOffset.x);
		EXPECT_FLOAT_EQ(textLeft(unitRow->messageText()), (*unit->children())[0]->getLayoutState().layoutOffset.x);
	}

	TEST_F(KitLayout, EmptyFieldKeepsTheWidthOfItsColumn) {
		// arrange
		ctx.localSize = math::vec2 { 200.F, 120.F };
		const auto text = uikit::makeInputText();
		const auto number = uikit::makeInputFloat("m");
		auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(text);
		column->addChild(number);

		// act
		mount(column);

		// assert
		EXPECT_FLOAT_EQ(text->getLayoutState().layoutSize.x, 200.F);
		EXPECT_FLOAT_EQ(number->getLayoutState().layoutSize.x, 200.F);
	}

	TEST_F(KitLayout, FieldHostReservesRingSpace) {
		using Names = uikit::UikitComponentNames;
		const auto& t = editor::ui::editorTokens;
		ctx.localSize = math::vec2 { 200.F, 120.F };

		const auto expectHost = [&](const FieldParts& parts_) {
			EXPECT_TRUE(hasClass(parts_.host, Names::fieldHost));
			EXPECT_FLOAT_EQ(parts_.host->getLayoutState().layoutSize.y, 34.F);
			EXPECT_FLOAT_EQ(parts_.host->getLayoutAttributes().valueOf<attr::BoxLayout::padding>().x, t.size.fieldRingSpace);
			EXPECT_FLOAT_EQ(parts_.host->getLayoutAttributes().valueOf<attr::BoxLayout::padding>().y, t.size.fieldRingSpace);
			EXPECT_FLOAT_EQ(parts_.host->getLayoutAttributes().valueOf<attr::BoxLayout::padding>().z, t.size.fieldRingSpace);
			EXPECT_FLOAT_EQ(parts_.host->getLayoutAttributes().valueOf<attr::BoxLayout::padding>().w, t.size.fieldRingSpace);
			EXPECT_FLOAT_EQ(parts_.host->getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>(), 0.F);
			EXPECT_FLOAT_EQ(parts_.well->getLayoutState().layoutSize.y, 28.F);
			EXPECT_FLOAT_EQ(parts_.well->getLayoutState().layoutSize.x, parts_.host->getLayoutState().layoutSize.x - 6.F);
		};

		const auto text = uikit::makeInputText();
		mountField(text);
		expectHost(fieldParts(text));

		const auto number = uikit::makeInputFloat("m");
		mountField(number);
		expectHost(fieldParts(number));
	}

	// The properties panel lays fields out in a grid which forces the cell height onto them.
	TEST_F(KitLayout, FieldKeepsWellHeightInPropertyGrid) {
		const auto& t = editor::ui::editorTokens;
		ctx.localSize = math::vec2 { 400.F, 120.F };

		auto grid = make_sptr<uikit::UniformGridLayout>();
		grid->set<attr::BoxLayout::widthGrow>(1.F);
		grid->set<attr::GridCell::cellMinHeight>({ ReflowUnitType::eAbsolute, t.size.fieldHostHeight });
		grid->set<attr::GridCell::cellMaxHeight>({ ReflowUnitType::eAbsolute, t.size.fieldHostHeight });
		grid->set<attr::GridCell::cellMinWidth>({ ReflowUnitType::eRelative, 1.F / 4.F });
		grid->set<attr::GridCell::cellMaxWidth>({ ReflowUnitType::eRelative, 1.F / 4.F });

		const auto number = uikit::makeInputFloat();
		number->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
		grid->addChild(make_sptr<uikit::Text>());
		grid->addChild(number);
		mountField(grid);

		const auto parts = fieldParts(number);
		EXPECT_FLOAT_EQ(parts.host->getLayoutState().layoutSize.y, t.size.fieldHostHeight);
		EXPECT_FLOAT_EQ(parts.well->getLayoutState().layoutSize.y, t.size.control);
	}

	TEST_F(KitLayout, DisableRecoloursUnitAndValueText) {
		using editor::ui::dimmed;
		const auto& n = editor::ui::editorTokens.coal;

		// No tick: the hosted texts have to follow the state by themselves.
		const auto expectDisabled = [&](const auto& field_) {
			const auto provider = mountField(field_);
			field_->disable();

			EXPECT_EQ(field_->valueText()->getStyleAttributes().template valueOf<attr::TextStyle::color>(), dimmed(n.n12));
			EXPECT_EQ(field_->unitText()->getStyleAttributes().template valueOf<attr::TextStyle::color>(), dimmed(n.n9));
		};

		expectDisabled(uikit::makeInputFloat("m"));
		expectDisabled(uikit::makeInputIntegral("px"));
	}

	TEST_F(KitLayout, DisableRecoloursTextFieldValue) {
		using editor::ui::dimmed;

		const auto field = uikit::makeInputText(uikit::UikitComponentNames::fieldText);
		const auto provider = mountField(field);

		// No tick: the hosted text has to follow the state by itself.
		field->disable();

		EXPECT_EQ(field->valueText()->getStyleAttributes().valueOf<attr::TextStyle::color>(), dimmed(editor::ui::editorTokens.coal.n12));
	}

	TEST_F(KitLayout, FieldUnitSitsAtRightEdge) {
		using Names = uikit::UikitComponentNames;
		const auto& t = editor::ui::editorTokens;
		ctx.localSize = math::vec2 { 200.F, 120.F };

		const auto number = uikit::makeInputFloat("m");
		mountField(number);
		const auto parts = fieldParts(number);
		ASSERT_EQ(parts.row.size(), 5uz);
		EXPECT_TRUE(isSurfaceOf(parts.row[0], Names::fieldPad));
		EXPECT_TRUE(hasClass(parts.row[1], Names::fieldText));
		EXPECT_TRUE(isSurfaceOf(parts.row[2], Names::fieldGap));
		EXPECT_TRUE(hasClass(parts.row[3], Names::fieldUnitText));
		EXPECT_TRUE(isSurfaceOf(parts.row[4], Names::fieldPad));
		EXPECT_FLOAT_EQ(parts.row[0]->getLayoutState().layoutSize.x, t.size.fieldPadX);
		EXPECT_FLOAT_EQ(parts.row[2]->getLayoutState().layoutSize.x, t.size.fieldGap);
		EXPECT_FLOAT_EQ(parts.row[4]->getLayoutState().layoutSize.x, t.size.fieldPadX);

		const auto& well = parts.well->getLayoutState();
		const auto& value = parts.row[1]->getLayoutState();
		const auto& unit = parts.row[3]->getLayoutState();
		EXPECT_FLOAT_EQ(unit.layoutOffset.x + unit.layoutSize.x, well.layoutOffset.x + well.layoutSize.x - t.size.fieldPadX);
		EXPECT_FLOAT_EQ(value.layoutOffset.x + value.layoutSize.x + t.size.fieldGap, unit.layoutOffset.x);
		EXPECT_FLOAT_EQ(value.layoutOffset.y + 0.5F * value.layoutSize.y, well.layoutOffset.y + 0.5F * well.layoutSize.y);
	}

	TEST_F(KitLayout, NarrowFieldEllipsizesInsteadOfGrowing) {
		const auto longText = StringView { "A very long value which cannot fit into a narrow field" };

		for (const auto& [component, ellipse] : {
				std::pair { uikit::UikitComponentNames::fieldText, attr::TextEllipse::end },
				std::pair { uikit::UikitComponentNames::fieldMonoText, attr::TextEllipse::front }
			}) {
			const auto wide = uikit::makeInputText(component);
			wide->setValue(longText);
			ctx.localSize = math::vec2 { 200.F, 120.F };
			mountField(wide);

			const auto narrow = uikit::makeInputText(component);
			narrow->setValue(longText);
			ctx.localSize = math::vec2 { 40.F, 120.F };
			mountField(narrow);

			const auto parts = fieldParts(narrow);
			EXPECT_LE(parts.host->getLayoutState().layoutSize.x, 40.F);
			EXPECT_FLOAT_EQ(parts.host->getLayoutState().layoutSize.y, 34.F);

			const auto value = narrow->valueText();
			EXPECT_TRUE(hasClass(value, component));
			EXPECT_EQ(value->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
			EXPECT_EQ(value->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>(), ellipse);
			EXPECT_FLOAT_EQ(value->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 1.F);
			EXPECT_EQ(value->getLayoutAttributes().valueOf<attr::BoxLayout::minWidth>().type, ReflowUnitType::eAbsolute);
			EXPECT_FLOAT_EQ(value->getLayoutAttributes().valueOf<attr::BoxLayout::minWidth>().value, 0.F);
			EXPECT_FLOAT_EQ(value->getLayoutState().layoutSize.y, wide->valueText()->getLayoutState().layoutSize.y);
		}
	}

	TEST_F(KitLayout, FieldShrinksBesideFixedSibling) {
		const auto sibling = std::make_shared<uikit::VerticalLayout>();
		sibling->getLayoutAttributes().set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 70.F });
		sibling->getLayoutAttributes().set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, 70.F });
		sibling->getLayoutAttributes().set<attr::BoxLayout::widthShrink>(0.F);
		const auto field = uikit::makeInputText(uikit::UikitComponentNames::fieldText);
		const auto row = std::make_shared<uikit::HorizontalLayout>();
		row->addChild(sibling);
		row->addChild(field);

		ctx.localSize = math::vec2 { 100.F, 120.F };
		mountField(row);

		const auto parts = fieldParts(field);
		EXPECT_FLOAT_EQ(sibling->getLayoutState().layoutSize.x, 70.F);
		EXPECT_LE(parts.host->getLayoutState().layoutSize.x, 30.F);
		EXPECT_FLOAT_EQ(parts.host->getLayoutState().layoutSize.y, 34.F);
		EXPECT_FLOAT_EQ(parts.host->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 1.F);
		EXPECT_FLOAT_EQ(parts.host->getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>(), 0.F);
	}

	TEST_F(KitLayout, NarrowFieldKeepsItsUnitSlot) {
		using Names = uikit::UikitComponentNames;
		const auto& t = editor::ui::editorTokens;

		const auto wide = uikit::makeInputFloat("m");
		wide->setEditText("1234567890.1234567890");
		ctx.localSize = math::vec2 { 200.F, 120.F };
		mountField(wide);

		const auto narrow = uikit::makeInputFloat("m");
		narrow->setEditText("1234567890.1234567890");
		ctx.localSize = math::vec2 { 40.F, 120.F };
		mountField(narrow);

		const auto parts = fieldParts(narrow);
		ASSERT_EQ(parts.row.size(), 5uz);
		EXPECT_LE(parts.host->getLayoutState().layoutSize.x, 40.F);
		EXPECT_FLOAT_EQ(parts.host->getLayoutState().layoutSize.y, 34.F);
		EXPECT_FLOAT_EQ(parts.well->getLayoutState().layoutSize.y, 28.F);

		EXPECT_TRUE(hasClass(parts.row[1], Names::fieldText));
		const auto value = narrow->valueText();
		EXPECT_EQ(value->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
		EXPECT_EQ(value->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::end);
		EXPECT_FLOAT_EQ(value->getLayoutState().layoutSize.y, wide->valueText()->getLayoutState().layoutSize.y);

		const auto unit = Cast<uikit::Text>(parts.row[3]);
		ASSERT_NE(unit, nullptr);
		EXPECT_TRUE(hasClass(unit, Names::fieldUnitText));
		EXPECT_EQ(unit->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
		EXPECT_FLOAT_EQ(unit->getStyleAttributes().valueOf<attr::TextStyle::fontSize>(), t.type.small);
		EXPECT_FLOAT_EQ(unit->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
		EXPECT_FLOAT_EQ(unit->getLayoutState().layoutSize.x, fieldParts(wide).row[3]->getLayoutState().layoutSize.x);
		EXPECT_FLOAT_EQ(parts.row[0]->getLayoutState().layoutSize.x, t.size.fieldPadX);
		EXPECT_FLOAT_EQ(parts.row[2]->getLayoutState().layoutSize.x, t.size.fieldGap);
		EXPECT_FLOAT_EQ(parts.row[4]->getLayoutState().layoutSize.x, t.size.fieldPadX);
	}

	TEST_F(KitLayout, FieldKeepsSizeAcrossStates) {
		using enum InteractiveStateFlagBits;
		ctx.localSize = math::vec2 { 200.F, 120.F };

		const auto number = uikit::makeInputFloat("m");
		const auto provider = mountField(number);
		const auto parts = fieldParts(number);
		const auto hostSize = parts.host->getLayoutState().layoutSize;
		const auto wellSize = parts.well->getLayoutState().layoutSize;

		const auto expectSameSize = [&](const ptr<const char> step_) {
			ReflowEngine::tick(state, provider, clone(ctx));
			EXPECT_FLOAT_EQ(parts.host->getLayoutState().layoutSize.x, hostSize.x) << step_;
			EXPECT_FLOAT_EQ(parts.host->getLayoutState().layoutSize.y, hostSize.y) << step_;
			EXPECT_FLOAT_EQ(parts.well->getLayoutState().layoutSize.x, wellSize.x) << step_;
			EXPECT_FLOAT_EQ(parts.well->getLayoutState().layoutSize.y, wellSize.y) << step_;
		};

		for (const auto& [bit, name] : { std::pair { eHover, "hover" }, std::pair { eFocus, "focus" }, std::pair { eWarning, "warning" } }) {
			number->setStyleState(bit, true);
			expectSameSize(name);
			number->setStyleState(bit, false);
		}

		number->setEditText("1.2.3");
		EXPECT_TRUE(hasState(number, eInvalid));
		expectSameSize("invalid");
		number->setStyleState(eDisable, true);
		expectSameSize("disabled");
	}

	TEST_F(KitLayout, FieldKeepsSizeDuringScrub) {
		using enum InteractiveStateFlagBits;
		const auto& t = editor::ui::editorTokens;
		ctx.localSize = math::vec2 { 200.F, 120.F };

		const auto number = uikit::makeInputFloat("m");
		const auto provider = mountField(number);
		const auto parts = fieldParts(number);
		const auto hostSize = parts.host->getLayoutState().layoutSize;
		const auto wellSize = parts.well->getLayoutState().layoutSize;

		number->scrubBy(45.F, 0u);
		ReflowEngine::tick(state, provider, clone(ctx));

		EXPECT_TRUE(hasState(number, eDrag));
		EXPECT_FLOAT_EQ(parts.host->getLayoutState().layoutSize.x, hostSize.x);
		EXPECT_FLOAT_EQ(parts.host->getLayoutState().layoutSize.y, hostSize.y);
		EXPECT_FLOAT_EQ(parts.well->getLayoutState().layoutSize.x, wellSize.x);
		EXPECT_FLOAT_EQ(parts.well->getLayoutState().layoutSize.y, wellSize.y);

		const auto unit = number->unitText();
		EXPECT_EQ(unit->getText(), "m");
		EXPECT_EQ(unit->getStyleAttributes().valueOf<attr::TextStyle::color>(), t.coal.n9);
		EXPECT_FLOAT_EQ(unit->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);

		const auto value = number->valueText();
		EXPECT_FLOAT_EQ(value->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 1.F);
		EXPECT_EQ(value->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);

		const auto& well = parts.well->getLayoutState();
		const auto& slot = unit->getLayoutState();
		EXPECT_FLOAT_EQ(slot.layoutOffset.x + slot.layoutSize.x, well.layoutOffset.x + well.layoutSize.x - t.size.fieldPadX);

		number->setStyleState(eFocus, true);
		ReflowEngine::tick(state, provider, clone(ctx));

		const auto surface = Cast<uikit::Surface>(parts.well);
		ASSERT_NE(surface, nullptr);
		EXPECT_TRUE(hasState(number, eDrag));

		// The theme keeps the ring width to itself, so a focused field which does not scrub is the reference
		const auto idle = uikit::makeInputFloat("m");
		const auto idleProvider = mountField(idle);
		idle->setStyleState(eFocus, true);
		ReflowEngine::tick(state, idleProvider, clone(ctx));
		const auto idleSurface = Cast<uikit::Surface>(fieldParts(idle).well);
		ASSERT_NE(idleSurface, nullptr);
		const auto ringWidth = idleSurface->getStyleAttributes().valueOf<attr::PaintStyle::ringWidth>();
		EXPECT_GT(ringWidth, 0.F);
		EXPECT_FLOAT_EQ(surface->getStyleAttributes().valueOf<attr::PaintStyle::ringWidth>(), ringWidth);
	}

	TEST_F(KitLayout, FieldKeepsSizeAcrossMixedAndChanged) {
		ctx.localSize = math::vec2 { 200.F, 120.F };

		const auto field = mountLabelled("Height", 160.F);
		const auto parts = fieldParts(field.input);
		const auto hostSize = parts.host->getLayoutState().layoutSize;
		const auto wellSize = parts.well->getLayoutState().layoutSize;
		const auto labelSize = field.label->getLayoutState().layoutSize;

		const auto expectSameSize = [&](const ptr<const char> step_) {
			ReflowEngine::tick(state, field.provider, clone(ctx));
			EXPECT_EQ(parts.host->getLayoutState().layoutSize, hostSize) << step_;
			EXPECT_EQ(parts.well->getLayoutState().layoutSize, wellSize) << step_;
			EXPECT_EQ(field.label->getLayoutState().layoutSize, labelSize) << step_;
			EXPECT_EQ(field.input->unitText()->getText(), "m") << step_;
		};

		field.input->setValue(1.5);
		expectSameSize("changed");
		EXPECT_TRUE(hasState(field.label->labelText(), InteractiveStateFlagBits::eSelected));

		field.input->setMixed(true);
		expectSameSize("mixed");

		const auto& n = editor::ui::editorTokens.coal;
		EXPECT_EQ(field.input->valueText()->getStyleAttributes().valueOf<attr::TextStyle::color>(), n.n9);
		parts.host->setStyleState(InteractiveStateFlagBits::eHover, true);
		ReflowEngine::tick(state, field.provider, clone(ctx));
		EXPECT_EQ(field.input->valueText()->getStyleAttributes().valueOf<attr::TextStyle::color>(), n.n9);
	}

	TEST_F(KitLayout, ResetRevealKeepsLabelText) {
		ctx.localSize = math::vec2 { 200.F, 120.F };

		const auto field = mountLabelled("Height", 160.F);
		field.input->setValue(1.5);
		ReflowEngine::tick(state, field.provider, clone(ctx));

		const auto text = field.label->labelText();
		const auto offset = text->getLayoutState().layoutOffset;
		const auto size = text->getLayoutState().layoutSize;
		ASSERT_FALSE(field.label->resetButton()->isEnabled());

		field.host->setStyleState(InteractiveStateFlagBits::eHover, true);
		ReflowEngine::tick(state, field.provider, clone(ctx));
		ReflowEngine::tick(state, field.provider, clone(ctx));

		ASSERT_TRUE(field.label->resetButton()->isEnabled());
		EXPECT_EQ(text->getLayoutState().layoutOffset, offset);
		EXPECT_EQ(text->getLayoutState().layoutSize, size);
	}

	TEST_F(KitLayout, ChangedDotInsetsLabelText) {
		ctx.localSize = math::vec2 { 200.F, 120.F };

		const auto field = mountLabelled("Height", 160.F);
		const auto text = field.label->labelText();
		const auto offset = text->getLayoutState().layoutOffset.x;
		const auto labelSize = field.label->getLayoutState().layoutSize;

		field.input->setValue(1.5);
		ReflowEngine::tick(state, field.provider, clone(ctx));
		ReflowEngine::tick(state, field.provider, clone(ctx));

		EXPECT_FLOAT_EQ(text->getLayoutState().layoutOffset.x, offset + 10.F);
		EXPECT_EQ(field.label->getLayoutState().layoutSize, labelSize);
	}

	TEST_F(KitLayout, NarrowFieldLabelKeepsResetInside) {
		ctx.localSize = math::vec2 { 200.F, 120.F };

		const auto field = mountLabelled("A label which is much longer than its narrow host", 40.F);
		field.input->setValue(1.5);
		field.host->setStyleState(InteractiveStateFlagBits::eHover, true);
		ReflowEngine::tick(state, field.provider, clone(ctx));
		ReflowEngine::tick(state, field.provider, clone(ctx));

		ASSERT_TRUE(field.label->resetButton()->isEnabled());
		const auto& label = field.label->getLayoutState();
		const auto& reset = field.label->resetButton()->getLayoutState();
		EXPECT_FLOAT_EQ(label.layoutSize.x, 40.F);
		EXPECT_GT(reset.layoutSize.x, 0.F);
		EXPECT_GE(reset.layoutOffset.x, label.layoutOffset.x);
		EXPECT_LE(reset.layoutOffset.x + reset.layoutSize.x, label.layoutOffset.x + label.layoutSize.x);

		const auto title = field.label->labelText();
		EXPECT_FLOAT_EQ(title->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 1.F);
		EXPECT_EQ(title->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::end);
		EXPECT_FLOAT_EQ(field.label->resetButton()->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
	}
}
