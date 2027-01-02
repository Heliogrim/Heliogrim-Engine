#include "pch.h"

/**/

#include <Editor.UI/Widget/ClickChip.hpp>
#include <Editor.UI/Widget/EditorIcon.hpp>
#include <Editor.UI/Widget/FoldHeader.hpp>
#include <Editor.UI/Widget/IconButton.hpp>
#include <Editor.UI.Panel/Kit/KitGalleryPanel.hpp>
#include <Editor.UI.Panel/Properties/ComponentTree.hpp>
#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>
#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>
#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/FieldLabel.hpp>
#include <Engine.Reflow.Uikit/Molecule/Layout/Stack.hpp>

#include "PanelTestKit.hpp"
#include "WidgetLookup.hpp"

import Editor.UI;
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

			// The widgets of the gallery section with this caption
			static Vector<sptr<Widget>> sectionOf(ref<const Vector<sptr<Widget>>> all_, const StringView title_) {
				auto result = Vector<sptr<Widget>> {};
				for (const auto& widget : all_) {
					const auto kids = widget->children();
					if (Cast<uikit::VerticalLayout>(widget) == nullptr || not kids || kids->empty()) {
						continue;
					}

					const auto caption = Cast<uikit::Text>((*kids)[0]);
					if (caption != nullptr && caption->getText() == title_) {
						collect(widget, result);
					}
				}
				return result;
			}

			template <typename Widget_>
			static Vector<sptr<Widget_>> allOf(ref<const Vector<sptr<Widget>>> widgets_) {
				auto result = Vector<sptr<Widget_>> {};
				for (const auto& widget : widgets_) {
					if (auto cast = Cast<Widget_>(widget)) {
						result.push_back(::hg::move(cast));
					}
				}
				return result;
			}

			// A column of the side panel's width, the whole gallery is wider by its form rows
			[[nodiscard]] static sptr<uikit::VerticalLayout> sidePanel(ref<const sptr<Widget>> content_) {
				auto host = make_sptr<uikit::VerticalLayout>();
				host->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 300.F });
				host->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, 300.F });
				host->addChild(content_);
				content_->setParent(host);
				return host;
			}

			// The content in a window with a router, so hover and click take the path they take in the editor
			struct Mounted {
				// Declared first, the window points at it
				BindingScheduler scheduler;
				std::chrono::steady_clock::time_point now {};
				sptr<Window> window;
				sptr<uikit::ThemeProvider> provider;
				EventRouter router;
				ReflowState state;
				LayoutContext context { math::vec2 { 0.F }, math::vec2 { 800.F, 12000.F }, 1.F };

				void tick() {
					now += std::chrono::milliseconds { 16 };
					::hg::discard = scheduler.tick(now);
					ReflowEngine::tick(state, window, clone(context));
				}

				[[nodiscard]] static math::vec2 centerOf(ref<const sptr<Widget>> widget_) {
					const auto& layout = widget_->getLayoutState();
					return layout.layoutOffset + layout.layoutSize * 0.5F;
				}

				void hover(const math::vec2 at_) {
					router.route(window, engine::input::event::MouseMoveEvent { at_, math::fvec2 { 0.F }, 0u, 0u });
				}

				void click(const math::vec2 at_) {
					hover(at_);
					const auto at = math::ivec2 { static_cast<s32>(at_.x), static_cast<s32>(at_.y) };
					router.route(window, engine::input::event::MouseButtonEvent { at, 1u, true, 0u });
					router.route(window, engine::input::event::MouseButtonEvent { at, 1u, false, 0u });
					tick();
				}
			};

			uptr<Mounted> mountWindow(ref<const sptr<Widget>> content_, const f32 width_ = 800.F) {
				auto mounted = make_uptr<Mounted>();
				mounted->context.localSize.x = width_;
				mounted->provider = mount(content_);
				mounted->window = make_sptr<Window>();
				mounted->window->setClientSize(math::vec2 { width_, 12000.F });
				mounted->window->setBindingScheduler(&mounted->scheduler);
				mounted->window->setContent(mounted->provider);
				mounted->tick();
				// A show inside a shown part runs a tick after it
				mounted->tick();
				mounted->router.registerWindow(mounted->window);
				return mounted;
			}

			// The first widget in the control column of the row with this label
			template <typename Widget_>
			static sptr<Widget_> controlOf(ref<const Vector<sptr<Widget>>> parts_, const StringView label_) {
				for (const auto& row : allOf<uikit::FieldRow>(parts_)) {
					if (row->label()->labelText()->getText() == label_) {
						return Cast<Widget_>((*row->controlColumn()->children())[0]);
					}
				}
				return nullptr;
			}

			// As typed and left, then one frame
			static void commitText(Mounted& mounted_, ref<const sptr<uikit::InputFloat>> number_, const StringView text_) {
				number_->setEditText(text_);
				number_->updateValueAndValidity(true, true);
				mounted_.tick();
			}

			static u32 shownBorders(ref<const sptr<uikit::CascadeSplit>> split_) {
				auto result = 0u;
				for (auto border = 0u; border < 3u; ++border) {
					result += split_->track()->handle(border)->state().isVisible() ? 1u : 0u;
				}
				return result;
			}

			// The "+N" chip of a gallery section, and the chips folded behind it
			struct Folded {
				sptr<uikit::OverflowRow> row;
				Vector<sptr<editor::ui::ClickChip>> chips;
				sptr<editor::ui::ClickChip> more;

			public:
				[[nodiscard]] sptr<editor::ui::ClickChip> chip(const StringView label_) const {
					const auto found = hg::FindIf(chips, [&](const auto& chip_) { return chip_->label() == label_; });
					return found != chips.end() ? *found : nullptr;
				}
			};

			[[nodiscard]] static Folded foldedOf(ref<const Vector<sptr<Widget>>> section_) {
				auto result = Folded {};
				for (const auto& row : allOf<uikit::OverflowRow>(section_)) {
					if (row->hiddenCount() == 0u) {
						continue;
					}

					auto parts = Vector<sptr<Widget>> {};
					collect(row, parts);
					result = { .row = row };
					for (auto& chip : allOf<editor::ui::ClickChip>(parts)) {
						if (chip->label().starts_with("+")) {
							result.more = ::hg::move(chip);

						} else if (chip->label() != "Add") {
							result.chips.emplace_back(::hg::move(chip));
						}
					}
				}
				return result;
			}

			[[nodiscard]] static bool popupOpen(ref<const Mounted> mounted_) {
				return WindowManager::get()->hasOpenPopup(mounted_.window.get());
			}

			[[nodiscard]] static sptr<Widget> popupText(ref<const Mounted> mounted_, const StringView text_) {
				return popupOpen(mounted_) ? findText(mounted_.window->layers().back()->host.lock(), text_) : nullptr;
			}

			[[nodiscard]] static bool lit(ref<const sptr<editor::ui::ClickChip>> chip_) {
				return static_cast<bool>(chip_->styleStates() & InteractiveStateFlagBits::eSelected);
			}

			// The name of the marked row of the open tree, empty without one
			[[nodiscard]] static String marked(ref<const Mounted> mounted_) {
				if (not popupOpen(mounted_)) {
					return {};
				}

				auto parts = Vector<sptr<Widget>> {};
				collect(mounted_.window->layers().back()->host.lock(), parts);
				const auto fields = allOf<uikit::SearchField>(parts);
				if (fields.empty()) {
					return {};
				}

				const auto view = std::static_pointer_cast<editor::ui::ComponentTree::tree_type>(
					fields.front()->parent()->children()->back()
				);
				const auto cursor = view->cursor();
				return cursor ? cursor->label : String {};
			}

			// Opens the tree of the folded row in the section, picks from it and closes it again
			void checkSampleTree(
				const StringView section_,
				ref<const Vector<String>> names_,
				const StringView shown_,
				const StringView folded_
			) {
				const auto service = make_sptr<uikit::TooltipService>();
				auto gallery = editor::ui::makeKitGalleryPanel(service);
				const auto mounted = mountWindow(gallery);
				mounted->tick();
				TestWindowManager::install(mounted->window);

				auto all = Vector<sptr<Widget>> {};
				collect(gallery, all);
				const auto section = sectionOf(all, section_);
				if (foldedOf(section).row == nullptr) {
					// Without a font the chips are narrow, so the narrow row needs less room to fold
					const auto row = allOf<uikit::OverflowRow>(section).back();
					row->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 60.F });
					row->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, 60.F });
					mounted->tick();
				}
				const auto folded = foldedOf(section);
				EXPECT_NE(folded.more, nullptr);
				const auto shown = folded.chip(shown_);
				const auto hidden = folded.chip(folded_);
				EXPECT_NE(shown, nullptr);
				EXPECT_NE(hidden, nullptr);

				if (folded.more != nullptr && shown != nullptr && hidden != nullptr) {
					EXPECT_TRUE(shown->state().isVisible());
					EXPECT_FALSE(hidden->state().isVisible());

					pressAt(mounted->window, middleOf(folded.more));
					mounted->tick();
					mounted->tick();
					EXPECT_TRUE(popupOpen(*mounted));
					for (const auto& name : names_) {
						EXPECT_NE(popupText(*mounted, name), nullptr) << name.c_str();
					}

					const auto first = popupText(*mounted, shown_);
					ASSERT_NE(first, nullptr);
					pressAt(mounted->window, middleOf(first));
					mounted->tick();
					mounted->tick();
					EXPECT_FALSE(popupOpen(*mounted));
					EXPECT_TRUE(lit(shown));
					EXPECT_FALSE(lit(folded.more));

					pressAt(mounted->window, middleOf(folded.more));
					mounted->tick();
					mounted->tick();
					EXPECT_EQ(marked(*mounted), String { shown_ });
					const auto second = popupText(*mounted, folded_);
					ASSERT_NE(second, nullptr);
					pressAt(mounted->window, middleOf(second));
					mounted->tick();
					mounted->tick();
					EXPECT_FALSE(popupOpen(*mounted));
					EXPECT_TRUE(lit(folded.more));
					EXPECT_FALSE(lit(shown));

					pressAt(mounted->window, middleOf(folded.more));
					mounted->tick();
					mounted->tick();
					EXPECT_EQ(marked(*mounted), String { folded_ });
					pressAt(mounted->window, middleOf(folded.more));
					mounted->tick();
					mounted->tick();
					EXPECT_FALSE(popupOpen(*mounted));
				}

				TestWindowManager::uninstall(mounted->window);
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

				auto label = uikit::makeFieldLabel(title_, Vector<SharedPtr<InputBase>> { input }, host);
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

			// The input a field row edits, the first one for a unit field.
			static sptr<InputBase> inputOf(const sptr<Widget>& row_) {
				auto parts = Vector<sptr<Widget>> {};
				collect(row_, parts);
				for (const auto& part : parts) {
					if (const auto input = asAnyInput(part)) {
						return input;
					}
				}
				return nullptr;
			}

			// InputBase itself has no type id to cast to.
			template <typename... Inputs_>
			static sptr<InputBase> asInput(const sptr<Widget>& widget_) {
				auto input = sptr<InputBase> {};
				((input = input ? input : sptr<InputBase> { Cast<Inputs_>(widget_) }), ...);
				return input;
			}

			static sptr<InputBase> asAnyInput(const sptr<Widget>& widget_) {
				return asInput<
					uikit::InputFloat, uikit::InputText, uikit::InputSegment,
					uikit::InputCheckbox, uikit::InputSwitch, uikit::InputDropdown
				>(widget_);
			}

			// Mixed is known to the typed inputs only
			template <typename... Inputs_>
			static bool isMixedInput(const sptr<Widget>& widget_) {
				const auto mixed = [](const auto& input_) { return input_ != nullptr && input_->isMixed(); };
				return (mixed(Cast<Inputs_>(widget_)) || ...);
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

	TEST_F(KitLayout, SearchFieldPlacesIconAndText) {
		auto column = make_sptr<uikit::VerticalLayout>();
		const auto icon = editor::ui::makeIcon("header.search"sv, uikit::UikitComponentNames::searchIcon, *column);
		const auto field = uikit::makeSearchField("Search", icon);
		column->addChild(field);
		const auto mounted = mountWindow(column);
		mounted->tick();

		const auto ring = editor::ui::editorTokens.size.fieldRingSpace;
		const auto& host = field->getContent()->getLayoutState();
		const auto& mark = icon->getLayoutState();
		const auto& value = field->valueText()->getLayoutState();

		EXPECT_FLOAT_EQ(host.layoutSize.y - 2.F * ring, 28.F);
		EXPECT_FLOAT_EQ(mark.layoutSize.x, 14.F);
		EXPECT_FLOAT_EQ(mark.layoutSize.y, 14.F);
		const auto above = mark.layoutOffset.y - host.layoutOffset.y - ring;
		const auto below = host.layoutOffset.y + host.layoutSize.y - ring - mark.layoutOffset.y - mark.layoutSize.y;
		EXPECT_FLOAT_EQ(above, 7.F);
		EXPECT_FLOAT_EQ(below, 7.F);
		EXPECT_FLOAT_EQ(mark.layoutOffset.x - host.layoutOffset.x - ring, 8.F);
		EXPECT_FLOAT_EQ(value.layoutOffset.x - mark.layoutOffset.x - mark.layoutSize.x, 6.F);
		const auto end = host.layoutOffset.x + host.layoutSize.x - ring;
		EXPECT_FLOAT_EQ(end - value.layoutOffset.x - value.layoutSize.x, 14.F);
	}

	TEST_F(KitLayout, SearchFieldKeepsItsSizeWithATotal) {
		auto column = make_sptr<uikit::VerticalLayout>();
		const auto icon = editor::ui::makeIcon("header.search"sv, uikit::UikitComponentNames::searchIcon, *column);
		const auto field = uikit::makeSearchField("Search", icon);
		column->addChild(field);
		const auto mounted = mountWindow(column);
		mounted->tick();

		const auto& host = field->getContent()->getLayoutState();
		const auto& mark = icon->getLayoutState();
		const auto& value = field->valueText()->getLayoutState();

		const auto height = host.layoutSize.y;
		const auto markPlace = mark.layoutOffset;
		const auto valuePlace = value.layoutOffset;

		field->setTrailing("4 hits");
		const auto& row = (*field->getContent()->children())[1];
		const auto& parts = *row->children();
		const auto total = Cast<uikit::Text>(parts[parts.size() - 2uz]);
		ASSERT_EQ(total->getText(), "4 hits");

		// Without a font the total is 0 wide
		total->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 40.F });
		mounted->tick();

		EXPECT_FLOAT_EQ(total->getLayoutState().layoutSize.x, 40.F);
		EXPECT_FLOAT_EQ(host.layoutSize.y, height);
		EXPECT_FLOAT_EQ(mark.layoutOffset.x, markPlace.x);
		EXPECT_FLOAT_EQ(mark.layoutOffset.y, markPlace.y);
		EXPECT_FLOAT_EQ(value.layoutOffset.x, valuePlace.x);
		EXPECT_FLOAT_EQ(value.layoutOffset.y, valuePlace.y);
	}

	TEST_F(KitLayout, IconButtonKeepsItsSize) {
		using enum InteractiveStateFlagBits;
		auto row = make_sptr<uikit::HorizontalLayout>();
		auto button = editor::ui::makeIconButton("panel.more"sv, {});
		row->addChild(button);
		const auto mounted = mountWindow(row);

		const auto expectSize = [&](const StringView state_) {
			mounted->tick();
			EXPECT_FLOAT_EQ(button->getLayoutState().layoutSize.x, 26.F) << state_;
			EXPECT_FLOAT_EQ(button->getLayoutState().layoutSize.y, 26.F) << state_;
		};

		expectSize("idle");
		for (const auto bit : { eHover, ePress, eFocus, eSelected }) {
			button->setStyleState(bit, true);
			expectSize("state");
			button->setStyleState(bit, false);
		}
		button->setEnabled(false);
		expectSize("disabled");
	}

	TEST_F(KitLayout, IconButtonCentresItsGlyph) {
		auto row = make_sptr<uikit::HorizontalLayout>();
		auto button = editor::ui::makeIconButton("panel.more"sv, {});
		row->addChild(button);
		const auto mounted = mountWindow(row);
		mounted->tick();

		const auto& box = button->getLayoutState();
		const auto& glyph = (*(*button->children())[1]->children())[0]->getLayoutState();
		const auto before = glyph.layoutOffset - box.layoutOffset;
		const auto after = box.layoutSize - before - glyph.layoutSize;

		EXPECT_FLOAT_EQ(before.x, 6.F);
		EXPECT_FLOAT_EQ(before.y, 6.F);
		EXPECT_FLOAT_EQ(after.x, 6.F);
		EXPECT_FLOAT_EQ(after.y, 6.F);
	}

	TEST_F(KitLayout, IconButtonFiresOnReleaseAndKeys) {
		using ::hg::engine::input::event::KeyboardEvent;
		auto calls = 0;
		auto row = make_sptr<uikit::HorizontalLayout>();
		auto button = editor::ui::makeIconButton("panel.more"sv, [&calls] { ++calls; });
		row->addChild(button);
		const auto mounted = mountWindow(row);

		const auto pressAll = [&] {
			mounted->click(Mounted::centerOf(button));
			mounted->router.route(mounted->window, KeyboardEvent { ::hg::engine::input::key::enter, true, 0u });
			mounted->router.route(mounted->window, KeyboardEvent { ::hg::engine::input::key::space, true, 0u });
		};

		pressAll();
		EXPECT_EQ(calls, 3);

		button->setEnabled(false);
		pressAll();
		EXPECT_EQ(calls, 3);
	}

	TEST_F(KitLayout, ChipKeepsItsSize) {
		using enum InteractiveStateFlagBits;
		auto row = make_sptr<uikit::HorizontalLayout>();
		auto chip = editor::ui::makeClickChip("Actor", {}, "panel.actor"sv);
		auto bare = editor::ui::makeClickChip("Actor", {});
		row->addChild(chip);
		row->addChild(bare);
		const auto mounted = mountWindow(row);

		mounted->tick();
		const auto idle = chip->getLayoutState().layoutSize;
		EXPECT_FLOAT_EQ(idle.y, 22.F);
		/* The text measures 0 without a font: pads, icon and gap are all of the width. */
		const auto& size = editor::ui::editorTokens.size;
		EXPECT_FLOAT_EQ(idle.x, 2.F * size.chipPadX + size.iconButtonGlyph + size.chipGap);
		EXPECT_FLOAT_EQ(bare->getLayoutState().layoutSize.x, 2.F * size.chipPadX);

		const auto expectSize = [&](const StringView state_) {
			mounted->tick();
			EXPECT_FLOAT_EQ(chip->getLayoutState().layoutSize.x, idle.x) << state_;
			EXPECT_FLOAT_EQ(chip->getLayoutState().layoutSize.y, idle.y) << state_;
		};

		for (const auto bit : { eHover, ePress, eFocus }) {
			chip->setStyleState(bit, true);
			expectSize("state");
			chip->setStyleState(bit, false);
		}
		chip->setOn(true);
		expectSize("on");
		chip->setEnabled(false);
		expectSize("disabled");
	}

	TEST_F(KitLayout, MoreChipKeepsItsWidthAndCentresItsText) {
		auto row = make_sptr<uikit::HorizontalLayout>();
		auto more = editor::ui::makeMoreChip({});
		more->setLabel("+2");
		row->addChild(more);
		const auto mounted = mountWindow(row);
		mounted->tick();

		const auto& size = editor::ui::editorTokens.size;
		EXPECT_FLOAT_EQ(more->getLayoutState().layoutSize.x, size.chipMoreWidth);
		EXPECT_FLOAT_EQ(more->getLayoutState().layoutSize.y, size.chipHeight);

		/* The text measures 0 without a font: the label is wide only if it takes the room of the chip. */
		const auto parts = Cast<uikit::HorizontalLayout>((*more->children())[1]);
		ASSERT_NE(parts, nullptr);
		const auto label = Cast<uikit::Text>((*parts->children())[1]);
		ASSERT_NE(label, nullptr);
		const auto& box = label->getLayoutState();
		EXPECT_FLOAT_EQ(box.layoutSize.x, size.chipMoreWidth - 2.F * size.chipPadX);
		EXPECT_FLOAT_EQ(box.layoutOffset.x - more->getLayoutState().layoutOffset.x, size.chipPadX);
		EXPECT_EQ(label->getStyleAttributes().valueOf<attr::TextStyle::textAlign>(), TextAlign::eMiddleCenter);
	}

	TEST_F(KitLayout, NarrowChipShrinksItsTextOnly) {
		auto row = make_sptr<uikit::HorizontalLayout>();
		auto chip = editor::ui::makeClickChip("A chip which cannot fit", {});
		chip->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 60.F });
		chip->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, 60.F });
		row->addChild(chip);
		const auto mounted = mountWindow(row);
		mounted->tick();

		EXPECT_FLOAT_EQ(chip->getLayoutState().layoutSize.x, 60.F);
		EXPECT_FLOAT_EQ(chip->getLayoutState().layoutSize.y, 22.F);
		EXPECT_EQ(chip->label(), "A chip which cannot fit");
		chip->setLabel("Actor");
		EXPECT_EQ(chip->label(), "Actor");

		/* Unit tests run without a font, so only the attributes can be checked. */
		const auto parts = Cast<uikit::HorizontalLayout>((*chip->children())[1]);
		ASSERT_NE(parts, nullptr);
		const auto label = Cast<uikit::Text>((*parts->children())[1]);
		ASSERT_NE(label, nullptr);
		EXPECT_EQ(label->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
		EXPECT_EQ(label->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::end);
		EXPECT_FLOAT_EQ(label->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 1.F);
		EXPECT_FLOAT_EQ(parts->getLayoutAttributes().get<attr::BoxLayout::widthShrink>(), 1.F);
		EXPECT_FLOAT_EQ(chip->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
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

	TEST_F(KitLayout, MixedSegmentLineSitsOnTheTrackEdgeAndMovesNothing) {
		const auto& t = editor::ui::editorTokens;
		ctx.localSize = math::vec2 { 300.F, 120.F };
		auto group = uikit::makeSegmentGroup(Vector<String> { "Local", "World", "Parent" });
		group->select(None);
		const auto& parts = *(*group->children())[1]->children();
		const auto provider = mountField(group);
		ASSERT_FLOAT_EQ(group->getLayoutState().layoutSize.y, t.size.control);

		// per segment: the item, its surface and its text
		const auto rects = [&parts] {
			auto result = Vector<math::vec2> {};
			for (const auto index : { 1uz, 3uz, 5uz }) {
				const auto& layers = *parts[index]->children();
				for (const auto& widget : { parts[index], layers[0], layers[1] }) {
					result.emplace_back(widget->getLayoutState().layoutOffset);
					result.emplace_back(widget->getLayoutState().layoutSize);
				}
			}
			return result;
		};
		const auto unmarked = rects();

		group->mark(Vector<u32> { 0u, 2u });
		ReflowEngine::tick(state, provider, clone(ctx));

		const auto marked = rects();
		ASSERT_EQ(marked.size(), unmarked.size());
		for (auto i = 0uz; i < marked.size(); ++i) {
			EXPECT_FLOAT_EQ(marked[i].x, unmarked[i].x) << i;
			EXPECT_FLOAT_EQ(marked[i].y, unmarked[i].y) << i;
		}

		const auto lineOf = [&parts](const std::size_t index_) {
			const auto& layers = *parts[index_]->children();
			return Cast<uikit::Surface>((*layers[2]->children())[0]);
		};
		for (const auto index : { 1uz, 5uz }) {
			ASSERT_EQ(parts[index]->children()->size(), 3uz);
			const auto& item = parts[index]->getLayoutState();
			const auto& track = group->getLayoutState();
			const auto& line = lineOf(index)->getLayoutState();
			EXPECT_FLOAT_EQ(line.layoutSize.x, t.size.mixedGlyphWidth);
			EXPECT_FLOAT_EQ(line.layoutSize.y, t.size.mixedGlyphHeight);
			EXPECT_FLOAT_EQ(line.layoutOffset.x + line.layoutSize.x * 0.5F, item.layoutOffset.x + item.layoutSize.x * 0.5F);
			EXPECT_FLOAT_EQ(line.layoutOffset.y + line.layoutSize.y, track.layoutOffset.y + track.layoutSize.y);

			// surface and text stay inside the border and the padding of the track
			const auto inset = t.size.segmentPad + t.size.border;
			for (const auto layer : { 0uz, 1uz }) {
				const auto& box = (*parts[index]->children())[layer]->getLayoutState();
				EXPECT_FLOAT_EQ(box.layoutOffset.y, track.layoutOffset.y + inset) << layer;
				EXPECT_FLOAT_EQ(box.layoutSize.y, t.size.control - 2.F * inset) << layer;
			}
		}

		const auto toggle = uikit::makeToggle();
		toggle->setMixed(true);
		toggle->setEnabled(false);
		const auto toggleProvider = mount(toggle);
		const auto row = Cast<uikit::HorizontalLayout>((*toggle->children())[1]);
		const auto knob = Cast<uikit::Surface>((*row->children())[1]);

		const auto enabledTint = lineOf(1uz)->getStyleAttributes().valueOf<attr::PaintStyle::tint>();
		group->setEnabled(false);
		EXPECT_NE(lineOf(1uz)->getStyleAttributes().valueOf<attr::PaintStyle::tint>(), enabledTint);
		EXPECT_EQ(
			lineOf(1uz)->getStyleAttributes().valueOf<attr::PaintStyle::tint>(),
			knob->getStyleAttributes().valueOf<attr::PaintStyle::tint>()
		);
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

	TEST_F(KitLayout, GalleryShowsTheComponentChipRows) {
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		/* The rows bind their chips through the scheduler of a window, their components one frame later. */
		const auto mounted = mountWindow(gallery);
		mounted->tick();

		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		/*
		 * 3 clickable chips, 2 overflow rows of 6 and "+N",
		 * component rows of 2, 2 and 6 behind the actor, each with "+N" and "Add".
		 */
		EXPECT_EQ(count<editor::ui::ClickChip>(all), 3uz + 2uz * 7uz + 5uz + 5uz + 9uz);
	}

	TEST_F(KitLayout, GallerySliderStatesKeepTheirRects) {
		const auto& t = editor::ui::editorTokens;
		ctx.localSize = math::vec2 { 800.F, 600.F };

		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		mount(gallery);

		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		// Box rules resolve without states, so no state layer can fail this: it guards the calls that set
		// hover, focus, disabled, mixed and read-only against changing the size or place of the handle.
		// Six states for each of the three scales, in the order of the gallery;
		// the sliders with numbers and the blends of the splits follow
		auto sliders = allOf<uikit::Slider>(sectionOf(all, "Sliders"));
		ASSERT_EQ(sliders.size(), 29uz);
		sliders.resize(18uz);

		for (auto i = 0uz; i < sliders.size(); i += 6uz) {
			const auto holds = [&](const auto slot_, const InteractiveStateFlagBits state_) {
				return static_cast<bool>(sliders[i + slot_]->track()->handle(0u)->styleStates() & state_);
			};

			EXPECT_TRUE(holds(1uz, InteractiveStateFlagBits::eHover)) << i;
			EXPECT_TRUE(holds(2uz, InteractiveStateFlagBits::eFocus)) << i;
			EXPECT_TRUE(holds(3uz, InteractiveStateFlagBits::eDisable)) << i;
		}

		auto offsets = Vector<math::vec2> {};
		for (const auto& slider : sliders) {
			const auto& first = sliders[offsets.size() / 6uz * 6uz];
			const auto handle = slider->track()->handle(0u);

			EXPECT_FLOAT_EQ(slider->getLayoutState().layoutSize.x, first->getLayoutState().layoutSize.x);
			EXPECT_FLOAT_EQ(handle->getLayoutState().layoutSize.x, t.size.sliderHandle);
			EXPECT_FLOAT_EQ(handle->getLayoutState().layoutSize.y, t.size.sliderHandle);
			offsets.emplace_back(handle->getLayoutState().layoutOffset - slider->getLayoutState().layoutOffset);
		}

		// Absolute offsets, so the differences carry rounding
		for (auto i = 0uz; i < offsets.size(); ++i) {
			EXPECT_NEAR(offsets[i].x, offsets[i / 6uz * 6uz].x, 0.01F) << i;
			EXPECT_NEAR(offsets[i].y, offsets[i / 6uz * 6uz].y, 0.01F) << i;
		}
	}

	TEST_F(KitLayout, SliderFieldSharesItsRow) {
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto provider = mount(gallery);

		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		const auto fields = allOf<uikit::SliderField>(sectionOf(all, "Sliders"));
		ASSERT_EQ(fields.size(), 7uz);

		for (const auto& field : fields) {
			// The host of the number, then the surface inside it
			auto parts = Vector<sptr<Widget>> {};
			collect(field->number()->getContent(), parts);

			const auto& row = field->getLayoutState();
			const auto& track = field->slider()->track()->getLayoutState();
			const auto& host = parts[0]->getLayoutState();
			const auto& surface = parts[1]->getLayoutState();

			EXPECT_FLOAT_EQ(surface.layoutSize.x, 64.F);
			EXPECT_NEAR(surface.layoutOffset.x - (track.layoutOffset.x + track.layoutSize.x), 8.F, 0.01F);
			EXPECT_NEAR(track.layoutOffset.x, row.layoutOffset.x, 0.01F);
			// The number ends the row, so the track has all that is left
			EXPECT_NEAR(host.layoutOffset.x + host.layoutSize.x, row.layoutOffset.x + row.layoutSize.x, 0.01F);
			EXPECT_GT(track.layoutSize.x, 64.F);
		}

		// Endless, above its span: the handle rests at the end and the number keeps the value
		const auto track = fields[1]->slider()->track();
		const auto& outer = track->getLayoutState();
		const auto& handle = track->handle(0u)->getLayoutState();
		EXPECT_NEAR(
			handle.layoutOffset.x + handle.layoutSize.x,
			outer.layoutOffset.x + outer.layoutSize.x - editor::ui::editorTokens.size.sliderHandleRing,
			0.01F
		);
		EXPECT_EQ(fields[1]->number()->valueText()->getText(), "500");
		EXPECT_DOUBLE_EQ(fields[1]->value(), 500.);
		// The refused text stays to be corrected, the value does not take it
		EXPECT_FALSE(fields[5]->message().empty());
		EXPECT_EQ(fields[5]->number()->valueText()->getText(), "9");
		EXPECT_DOUBLE_EQ(fields[5]->value(), 2.);
	}

	TEST_F(KitLayout, RangeFieldSharesItsRow) {
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto provider = mount(gallery);

		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		const auto fields = allOf<uikit::RangeField>(sectionOf(all, "Sliders"));
		ASSERT_EQ(fields.size(), 8uz);

		for (const auto& field : fields) {
			const auto& row = field->getLayoutState();
			const auto& slider = field->slider()->getLayoutState();

			EXPECT_GE(slider.layoutSize.x, 60.F);
			EXPECT_NEAR(slider.layoutOffset.x, row.layoutOffset.x, 0.01F);

			auto end = slider.layoutOffset.x + slider.layoutSize.x;
			for (u32 i = 0u; i < 2u; ++i) {
				// The host of the number, then the surface inside it
				auto parts = Vector<sptr<Widget>> {};
				collect(field->number(i)->getContent(), parts);
				const auto& surface = parts[1]->getLayoutState();

				EXPECT_FLOAT_EQ(surface.layoutSize.x, 54.F);
				// The two numbers are 11 apart, the gap takes off the ring space of one of them only
				EXPECT_NEAR(surface.layoutOffset.x - end, i == 0u ? 8.F : 11.F, 0.01F);
				end = surface.layoutOffset.x + surface.layoutSize.x;
			}
		}

		// Touching handles, mixed in the high end only, and the refused low number
		EXPECT_DOUBLE_EQ(fields[1]->value().x, fields[1]->value().y);
		EXPECT_FALSE(fields[2]->number(0u)->isMixed());
		EXPECT_TRUE(fields[2]->number(1u)->isMixed());
		EXPECT_FALSE(fields[5]->message().empty());
		EXPECT_EQ(fields[5]->number(0u)->valueText()->getText(), "0.9");
		EXPECT_DOUBLE_EQ(fields[5]->value().x, 0.25);
		EXPECT_DOUBLE_EQ(fields[5]->value().y, 0.75);

		// A focused low end, then a log scale from 0.1 to 320 m with an end in the middle
		const auto focused = fields[6]->slider()->track();
		EXPECT_TRUE(static_cast<bool>(focused->handle(0u)->styleStates() & InteractiveStateFlagBits::eFocus));
		EXPECT_FALSE(static_cast<bool>(focused->handle(1u)->styleStates() & InteractiveStateFlagBits::eFocus));
		EXPECT_NEAR(fields[7]->slider()->track()->position(1u), 0.5, 0.001);
		EXPECT_EQ(fields[7]->number(1u)->unitText()->getText(), "m");
	}

	TEST_F(KitLayout, ARangeRowFitsTheSidePanel) {
		// arrange
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto found = sectionOf(all, "Sliders");
		ASSERT_FALSE(found.empty());
		auto parts = Vector<sptr<Widget>> {};
		collect(found.front(), parts);

		// act
		// Each row alone, its neighbours in the gallery stretch it to their own width
		auto mounted = Vector<uptr<Mounted>> {};
		auto rows = Vector<sptr<uikit::FieldRow>> {};
		for (const auto& row : allOf<uikit::FieldRow>(parts)) {
			auto inside = Vector<sptr<Widget>> {};
			collect(row, inside);
			if (not allOf<uikit::RangeField>(inside).empty()) {
				rows.emplace_back(row);
				mounted.emplace_back(mountWindow(sidePanel(row)));
			}
		}

		// assert
		ASSERT_FALSE(rows.empty());
		for (const auto& row : rows) {
			EXPECT_GT(row->getLayoutState().layoutSize.x, 0.F);
			EXPECT_LE(row->getLayoutState().layoutSize.x, 300.F);
		}
	}

	TEST_F(KitLayout, SliderRingIsNotCut) {
		constexpr auto ends = std::array { 0., 1. };
		ctx.localSize = math::vec2 { 160.F, 40.F };

		for (const auto end : ends) {
			const auto slider = uikit::makeSlider(uikit::SliderScale::eLinear);
			slider->setValue(end);
			// The provider has to live on, or the focus below resolves against no theme
			const auto provider = mount(slider);

			const auto track = slider->track();
			const auto& outer = track->getLayoutState();
			const auto handle = track->handle(0u);
			handle->setStyleState(InteractiveStateFlagBits::eFocus, true);
			const auto ring = handle->getStyleAttributes().valueOf<attr::PaintStyle::ringWidth>();
			const auto& inner = handle->getLayoutState();

			EXPECT_GT(ring, 0.F) << end;
			EXPECT_GE(inner.layoutOffset.x - ring, outer.layoutOffset.x) << end;
			EXPECT_GE(inner.layoutOffset.y - ring, outer.layoutOffset.y) << end;
			EXPECT_LE(
				inner.layoutOffset.x + inner.layoutSize.x + ring,
				outer.layoutOffset.x + outer.layoutSize.x
			) << end;
			EXPECT_LE(
				inner.layoutOffset.y + inner.layoutSize.y + ring,
				outer.layoutOffset.y + outer.layoutSize.y
			) << end;
		}
	}

	TEST_F(KitLayout, DirectionStatesKeepTheirRects) {
		ctx.localSize = math::vec2 { 800.F, 600.F };
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto provider = mount(gallery);
		// The message of the refused entry shows a tick later
		ReflowEngine::tick(state, provider, clone(ctx));

		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto rows = allOf<uikit::FieldRow>(sectionOf(all, "Direction"));
		ASSERT_EQ(rows.size(), 9uz);

		// Place within the row and size of the globe, both numbers and the label
		const auto rectsOf = [](ref<const sptr<uikit::FieldRow>> row_) {
			const auto label = row_->label()->labelText()->getText();
			const auto field = controlOf<uikit::DirectionField>(Vector<sptr<Widget>> { row_ }, label);
			const auto origin = row_->getLayoutState().layoutOffset;
			auto result = std::array<math::vec4, 4> {};
			auto i = 0uz;
			for (const auto& part : std::array<sptr<Widget>, 4> {
					field->globe(), field->number(0u), field->number(1u), row_->label()
				}) {
				const auto& box = part->getLayoutState();
				result[i++] = math::vec4 { box.layoutOffset - origin, box.layoutSize };
			}
			return result;
		};

		// Each row shows the state it names
		const auto fieldOf = [&rows](const auto row_) {
			const auto label = rows[row_]->label()->labelText()->getText();
			return controlOf<uikit::DirectionField>(Vector<sptr<Widget>> { rows[row_] }, label);
		};
		const auto wearsBack = [](ref<const sptr<uikit::DirectionField>> field_) {
			auto parts = Vector<sptr<Widget>> {};
			collect(field_->globe()->dial(), parts);
			return hg::FindIf(parts, [](const auto& part_) {
				return isSurfaceOf(part_, uikit::UikitComponentNames::directionGlobeDotBack);
			}) != parts.end();
		};
		EXPECT_TRUE(hasState(fieldOf(1uz)->globe(), InteractiveStateFlagBits::eHover));
		EXPECT_TRUE(hasState(fieldOf(2uz)->globe(), InteractiveStateFlagBits::eFocus));
		EXPECT_TRUE(wearsBack(fieldOf(3uz)));
		EXPECT_FALSE(wearsBack(fieldOf(0uz)));
		EXPECT_EQ(fieldOf(4uz)->value().x, 0.);
		EXPECT_EQ(fieldOf(4uz)->value().y, 90.);
		EXPECT_TRUE(fieldOf(5uz)->number(0u)->isMixed());
		EXPECT_FALSE(fieldOf(5uz)->number(1u)->isMixed());
		EXPECT_TRUE(hasState(fieldOf(7uz)->globe(), InteractiveStateFlagBits::eDisable));
		for (auto axis = 0u; axis < 2u; ++axis) {
			EXPECT_TRUE(hasState(fieldOf(7uz)->number(axis), InteractiveStateFlagBits::eDisable)) << axis;
			EXPECT_TRUE(fieldOf(8uz)->number(axis)->isReadOnly()) << axis;
		}

		const auto idle = rectsOf(rows[0]);
		for (const auto& rect : idle) {
			EXPECT_GT(rect.z, 0.F);
			EXPECT_GT(rect.w, 0.F);
		}
		for (auto row = 1uz; row < rows.size(); ++row) {
			const auto rects = rectsOf(rows[row]);
			for (auto part = 0uz; part < idle.size(); ++part) {
				EXPECT_NEAR(rects[part].x, idle[part].x, 0.01F) << row << " " << part;
				EXPECT_NEAR(rects[part].z, idle[part].z, 0.01F) << row << " " << part;
				// Without a font the dot of a changed value is higher than the label, so the label keeps its middle
				if (part == 3uz) {
					EXPECT_NEAR(rects[part].y + rects[part].w * 0.5F, idle[part].y + idle[part].w * 0.5F, 0.01F) << row;
					continue;
				}

				EXPECT_NEAR(rects[part].y, idle[part].y, 0.01F) << row << " " << part;
				EXPECT_NEAR(rects[part].w, idle[part].w, 0.01F) << row << " " << part;
			}
		}

		// The invalid row is higher by its message only
		const auto height = rows[0]->getLayoutState().layoutSize.y;
		for (auto row = 1uz; row < rows.size(); ++row) {
			const auto message = row == 6uz ? rows[row]->messageText()->getLayoutState().layoutSize.y : 0.F;
			EXPECT_NEAR(rows[row]->getLayoutState().layoutSize.y, height + message, 0.01F) << row;
		}
		EXPECT_GT(rows[6]->getLayoutState().layoutSize.y, height);
	}

	TEST_F(KitLayout, DirectionRingsAreNotCut) {
		using Names = uikit::UikitComponentNames;
		ctx.localSize = math::vec2 { 320.F, 200.F };

		// Left, top, right and bottom of what the ring of a part paints
		const auto ringOf = [](ref<const sptr<Widget>> part_, const f32 ring_) {
			const auto& box = part_->getLayoutState();
			return math::vec4 {
				box.layoutOffset - math::vec2 { ring_, ring_ },
				box.layoutOffset + box.layoutSize + math::vec2 { ring_, ring_ }
			};
		};
		const auto meet = [](ref<const math::vec4> a_, ref<const math::vec4> b_) {
			return a_.x <= b_.z && b_.x <= a_.z && a_.y <= b_.w && b_.y <= a_.w;
		};

		for (auto focused = 0u; focused < 3u; ++focused) {
			const auto field = uikit::makeDirectionField();
			const auto row = uikit::makeFieldRow("Direction"sv, field);
			const auto provider = mount(row);

			const auto face = sptr<Widget> { field->globe()->dial()->face() };
			const auto wells = std::array<sptr<Widget>, 2> {
				surfaceOf(field->number(0u), Names::field),
				surfaceOf(field->number(1u), Names::field)
			};
			const auto owner = focused == 0u ? sptr<Widget> { field->globe() } : field->number(focused - 1u);
			owner->setStyleState(InteractiveStateFlagBits::eFocus, true);
			ReflowEngine::tick(state, provider, clone(ctx));

			const auto part = focused == 0u ? face : wells[focused - 1u];
			const auto ring = Cast<uikit::Surface>(part)->getStyleAttributes().valueOf<attr::PaintStyle::ringWidth>();
			EXPECT_GT(ring, 0.F) << focused;

			const auto painted = ringOf(part, ring);
			auto clipping = 0u;
			for (auto parent = part->parent(); parent != nullptr; parent = parent->parent()) {
				const auto clips = Cast<uikit::HorizontalLayout>(parent) != nullptr
					|| Cast<uikit::VerticalLayout>(parent) != nullptr;
				if (not clips) {
					continue;
				}

				++clipping;

				const auto outer = ringOf(parent, 0.F);
				EXPECT_GE(painted.x, outer.x) << focused << parent->getTag();
				EXPECT_GE(painted.y, outer.y) << focused << parent->getTag();
				EXPECT_LE(painted.z, outer.z) << focused << parent->getTag();
				EXPECT_LE(painted.w, outer.w) << focused << parent->getTag();
			}
			EXPECT_GT(clipping, 0u) << focused;
			for (const auto& other : std::array { face, wells[0], wells[1] }) {
				if (other != part) {
					EXPECT_FALSE(meet(painted, ringOf(other, 0.F))) << focused << other->getTag();
				}
			}
		}
	}

	TEST_F(KitLayout, DirectionRowIsCentred) {
		using Names = uikit::UikitComponentNames;
		// shortcut: no font here, the width of "Elevation" at 11.5 px is an estimate, measure it once a test has a font
		constexpr auto elevationTextWidth = 50.F;
		ctx.localSize = math::vec2 { 320.F, 200.F };

		const auto field = uikit::makeDirectionField();
		const auto row = uikit::makeFieldRow("Direction"sv, field);
		const auto provider = mount(row);

		const auto leading = [&field](const u32 axis_) {
			auto parts = Vector<sptr<Widget>> {};
			collect(field->number(axis_), parts);
			const auto texts = allOf<uikit::Text>(parts);
			const auto found = hg::FindIf(texts, [axis_](const auto& text_) {
				return text_->getText() == (axis_ == 0u ? "Azimuth" : "Elevation");
			});
			return found != texts.end() ? *found : nullptr;
		};
		for (auto axis = 0u; axis < 2u; ++axis) {
			const auto text = leading(axis);
			ASSERT_NE(text, nullptr);
			const auto& padding = text->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
			text->set<attr::BoxLayout::minWidth>(
				{ ReflowUnitType::eAbsolute, elevationTextWidth + padding.x + padding.z }
			);
		}
		ReflowEngine::tick(state, provider, clone(ctx));

		const auto middle = [](ref<const Widget> widget_) {
			const auto& box = widget_.getLayoutState();
			return box.layoutOffset.y + box.layoutSize.y * 0.5F;
		};
		EXPECT_NEAR(middle(*field->globe()), middle(*row->label()), 0.5F);
		EXPECT_NEAR(middle(*field->number(0u)->parent()), middle(*row->label()), 0.5F);

		for (auto axis = 0u; axis < 2u; ++axis) {
			const auto text = leading(axis);
			const auto well = surfaceOf(field->number(axis), Names::field);
			EXPECT_NEAR(middle(*text), middle(*well), 0.5F) << axis;
			const auto& padding = text->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
			EXPECT_GE(padding.w, editor::ui::editorTokens.size.fieldTextDescent) << axis;
			EXPECT_GE(text->getLayoutState().layoutSize.y, padding.y + padding.w) << axis;
		}

		// In a 320 panel the whole names leave too little room for the value, so this is the mockup's width
		ctx.localSize.x = 400.F;
		ReflowEngine::tick(state, provider, clone(ctx));
		for (auto axis = 0u; axis < 2u; ++axis) {
			const auto parts = fieldParts(field->number(axis));
			const auto value = std::ranges::find_if(
				parts.row,
				[](const auto& part_) { return hasClass(part_, Names::fieldText); }
			);
			ASSERT_NE(value, parts.row.end());
			EXPECT_GE((*value)->getLayoutState().layoutSize.x, 38.F) << axis;
		}
	}

	TEST_F(KitLayout, ColourHandleRingsAreNotCut) {
		using Names = uikit::UikitComponentNames;

		const auto expectInside = [](
			ref<const Widget> handle_,
			ref<const Widget> clip_,
			const f32 ring_,
			const auto what_
		) {
			const auto& inner = handle_.getLayoutState();
			const auto& outer = clip_.getLayoutState();
			EXPECT_GE(inner.layoutOffset.x - ring_, outer.layoutOffset.x) << what_;
			EXPECT_GE(inner.layoutOffset.y - ring_, outer.layoutOffset.y) << what_;
			EXPECT_LE(inner.layoutOffset.x + inner.layoutSize.x + ring_, outer.layoutOffset.x + outer.layoutSize.x)
				<< what_;
			EXPECT_LE(inner.layoutOffset.y + inner.layoutSize.y + ring_, outer.layoutOffset.y + outer.layoutSize.y)
				<< what_;
		};

		ctx.localSize = math::vec2 { 160.F, 40.F };
		for (const auto make : { &uikit::makeHueBar, &uikit::makeKelvinBar }) {
			for (const auto end : { 0., 1. }) {
				const auto bar = make();
				bar->setPosition(0u, end);
				const auto handle = bar->handle(0u);
				// Ahead of the mount, which resolves the style of the state
				handle->setStyleState(InteractiveStateFlagBits::eFocus, true);
				const auto provider = mount(bar);

				const auto ring = handle->getStyleAttributes().valueOf<attr::PaintStyle::ringWidth>();
				EXPECT_FLOAT_EQ(ring, editor::ui::editorTokens.size.sliderHandleRing) << end;
				expectInside(*handle, *bar, ring, end);
			}
		}

		// The handle of an area hangs over its edges, so the gallery row around it has to leave the room
		ctx.localSize = math::vec2 { 800.F, 600.F };
		const auto corners = std::array {
			math::dvec2 { 0., 0. }, math::dvec2 { 1., 0. }, math::dvec2 { 0., 1. }, math::dvec2 { 1., 1. }
		};
		for (const auto& corner : corners) {
			const auto service = make_sptr<uikit::TooltipService>();
			const auto gallery = editor::ui::makeKitGalleryPanel(service);
			auto all = Vector<sptr<Widget>> {};
			collect(gallery, all);
			const auto areas = allOf<uikit::ColorArea>(all);
			ASSERT_EQ(areas.size(), 4uz);
			for (const auto& area : areas) {
				area->setAreaPosition(corner);
				area->setStyleState(InteractiveStateFlagBits::eFocus, true);
			}
			const auto provider = mount(gallery);

			for (const auto& area : areas) {
				const auto handle = surfaceOf(area, Names::colorAreaHandle);
				ASSERT_NE(handle, nullptr);
				const auto ring = handle->getStyleAttributes().valueOf<attr::PaintStyle::ringWidth>();
				// The focus ring shows that the handle took the state of its area, a disabled one keeps the dark ring
				const auto disabled = static_cast<bool>(area->styleStates() & InteractiveStateFlagBits::eDisable);
				const auto& sizes = editor::ui::editorTokens.size;
				EXPECT_FLOAT_EQ(ring, disabled ? sizes.colorHandleDarkRing : sizes.sliderHandleRing);
				ASSERT_NE(area->parent(), nullptr);
				expectInside(*handle, *area->parent(), ring, corner.x * 10. + corner.y);
			}
		}
	}

	TEST_F(KitLayout, DisabledColourGradientsFade) {
		const auto alphaOf = [](ref<const sptr<Widget>> paint_) {
			auto buffer = ReflowCommandBuffer {};
			paint_->render(&buffer);
			auto alpha = 0u;
			for (const auto* commands : { &buffer._alpha, &buffer._opaque }) {
				for (const auto& vertex : commands->vertices) {
					alpha = std::max<u32>(alpha, vertex.color.w);
				}
			}
			return alpha;
		};

		const auto expectFade = [&](ref<const sptr<Widget>> part_, const std::size_t paints_) {
			const auto provider = mount(part_);
			auto idle = Vector<u32> {};
			for (auto i = 0uz; i < paints_; ++i) {
				idle.emplace_back(alphaOf((*part_->children())[i]));
				EXPECT_GT(idle.back(), 0u) << i;
			}
			part_->setStyleState(InteractiveStateFlagBits::eDisable, true);
			for (auto i = 0uz; i < paints_; ++i) {
				EXPECT_LT(alphaOf((*part_->children())[i]), idle[i]) << i;
			}
		};

		ctx.localSize = math::vec2 { 160.F, 140.F };
		expectFade(uikit::makeColorArea(), 2uz);
		ctx.localSize = math::vec2 { 160.F, 40.F };
		expectFade(uikit::makeHueBar(), 1uz);
		expectFade(uikit::makeKelvinBar(), 1uz);
	}

	TEST_F(KitLayout, GalleryColourPartsKeepTheirRects) {
		const auto& sz = editor::ui::editorTokens.size;
		ctx.localSize = math::vec2 { 800.F, 600.F };

		const auto service = make_sptr<uikit::TooltipService>();
		const auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto provider = mount(gallery);

		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto gradients = sectionOf(all, "Gradients");
		const auto swatches = sectionOf(all, "Swatches");

		const auto bars = allOf<uikit::SliderTrack>(gradients);
		const auto areas = allOf<uikit::ColorArea>(gradients);
		const auto colours = allOf<uikit::ColorSwatch>(swatches);
		// Hue and Kelvin in 4 states, the area in 4; the colour and the recent in 3 states, one empty
		ASSERT_EQ(bars.size(), 8uz);
		ASSERT_EQ(areas.size(), 4uz);
		ASSERT_EQ(colours.size(), 7uz);

		const auto expectSize = [](ref<const Widget> widget_, const math::vec2 size_, const std::size_t index_) {
			const auto& layout = widget_.getLayoutState();
			EXPECT_FLOAT_EQ(layout.layoutSize.x, size_.x) << index_;
			EXPECT_FLOAT_EQ(layout.layoutSize.y, size_.y) << index_;
		};

		// Every state has the rect of the idle one
		const auto barSize = bars[0]->getLayoutState().layoutSize;
		EXPECT_FLOAT_EQ(barSize.y, sz.colorBarHandleHeight + 2.F * sz.sliderHandleRing);
		EXPECT_GT(barSize.x, 0.F);
		for (auto i = 0uz; i < bars.size(); ++i) {
			expectSize(*bars[i], barSize, i);
		}

		const auto areaSize = areas[0]->getLayoutState().layoutSize;
		EXPECT_FLOAT_EQ(areaSize.y, sz.colorAreaHeight);
		EXPECT_GT(areaSize.x, 0.F);
		for (auto i = 0uz; i < areas.size(); ++i) {
			expectSize(*areas[i], areaSize, i);
		}

		for (auto i = 0uz; i < colours.size(); ++i) {
			expectSize(*colours[i], math::vec2 { sz.colorSwatchWidth, sz.colorSwatchHeight }, i);
		}

		for (auto i = 0uz; i < bars.size(); ++i) {
			const auto handle = bars[i]->handle(0u);
			expectSize(*handle, math::vec2 { sz.colorBarHandleWidth, sz.colorBarHandleHeight }, i);
		}

		for (auto i = 0uz; i < areas.size(); ++i) {
			const auto handle = surfaceOf(areas[i], uikit::UikitComponentNames::colorAreaHandle);
			ASSERT_NE(handle, nullptr);
			expectSize(*handle, math::vec2 { sz.colorAreaHandle, sz.colorAreaHandle }, i);
		}

		// The surfaces inside a part keep the rects of those of the idle one
		const auto expectInner = [&](const auto& parts_) {
			for (auto i = 1uz; i < parts_.size(); ++i) {
				const auto& inner = *parts_[i]->children();
				const auto& idle = *parts_[0]->children();
				ASSERT_EQ(inner.size(), idle.size()) << i;
				for (auto j = 0uz; j < inner.size(); ++j) {
					expectSize(*inner[j], idle[j]->getLayoutState().layoutSize, i * 10uz + j);
				}
			}
		};
		expectInner(bars);
		expectInner(areas);
		expectInner(colours);
	}

	TEST_F(KitLayout, GalleryColorPickersWrapWithThePage) {
		// The other sections keep the gallery wider than a picker, so one column needs the section on its own
		struct Page {
			f32 width;
			std::size_t columns;
			bool alone;
		};
		for (const auto [width, columns, alone] : {
			Page { 1200.F, 3uz, false },
			Page { 700.F, 2uz, false },
			Page { 400.F, 1uz, true }
		}) {
			SCOPED_TRACE(width);
			const auto service = make_sptr<uikit::TooltipService>();
			const auto gallery = editor::ui::makeKitGalleryPanel(service);
			auto all = Vector<sptr<Widget>> {};
			collect(gallery, all);
			const auto root = sectionOf(all, "Color picker");
			ASSERT_FALSE(root.empty());

			const auto mounted = mountWindow(alone ? root.front() : sptr<Widget> { gallery }, width);
			// The pages are built on a tick, and laid out on the next one
			mounted->tick();
			mounted->tick();

			auto section = Vector<sptr<Widget>> {};
			collect(root.front(), section);
			const auto pickers = allOf<uikit::ColorPicker>(section);
			ASSERT_EQ(pickers.size(), 3uz);

			for (const auto& picker : pickers) {
				EXPECT_FLOAT_EQ(picker->getLayoutState().layoutSize.x, 250.F);
				ASSERT_GT(picker->getLayoutState().layoutSize.y, 0.F);
			}

			const auto& first = pickers[0]->getLayoutState();
			for (auto i = 1uz; i < pickers.size(); ++i) {
				const auto& next = pickers[i]->getLayoutState();
				const auto& left = pickers[i - i % columns]->getLayoutState();
				if (i % columns == 0uz) {
					EXPECT_FLOAT_EQ(next.layoutOffset.x, first.layoutOffset.x) << i;
					const auto& above = pickers[i - columns]->getLayoutState();
					EXPECT_GE(next.layoutOffset.y, above.layoutOffset.y + above.layoutSize.y) << i;

				} else {
					EXPECT_FLOAT_EQ(next.layoutOffset.y, left.layoutOffset.y) << i;
					const auto& prev = pickers[i - 1uz]->getLayoutState();
					EXPECT_GE(next.layoutOffset.x, prev.layoutOffset.x + prev.layoutSize.x) << i;
				}
			}

			for (const auto& widget : section) {
				const auto& layout = widget->getLayoutState();
				EXPECT_LE(layout.layoutOffset.x + layout.layoutSize.x, width + 0.5F) << widget->getTag();
			}
		}
	}

	TEST_F(KitLayout, GalleryColorPickersShowTheEventAndShareRecents) {
		const auto service = make_sptr<uikit::TooltipService>();
		const auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery, 1200.F);
		mounted->tick();
		mounted->tick();

		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto pickers = allOf<uikit::ColorPicker>(sectionOf(all, "Color picker"));
		ASSERT_EQ(pickers.size(), 3uz);
		EXPECT_EQ(pickers[0]->tab(), uikit::ColorPickerTab::eTemperature);
		EXPECT_EQ(pickers[1]->tab(), uikit::ColorPickerTab::eRgb);
		EXPECT_EQ(pickers[2]->tab(), uikit::ColorPickerTab::eHsv);
		EXPECT_FALSE(pickers[0]->kelvinField()->value().empty());

		const auto hexOf = [&] { return String { math::formatHexColor(math::linearToSrgb(pickers[2]->value())) }; };
		const auto shows = [&](const String& hex_) {
			return hexOf() == hex_ && pickers[2]->hexField()->value() == hex_;
		};
		const auto line = [&](const StringView phase_) {
			const auto hex = math::formatHexColor(math::linearToSrgb(pickers[2]->value()));
			const auto text = std::format("Last event: {} {}", phase_, std::string_view { hex });
			return findText(gallery, text) != nullptr;
		};
		const auto press = [&](const auto key_) {
			// Enter on a recent swatch would pick it instead
			mounted->router.focus(mounted->window, pickers[2]->hexField());
			mounted->router.route(mounted->window, engine::input::event::KeyboardEvent { key_, true, 0u });
			mounted->tick();
		};
		const auto filled = [&](const std::size_t picker_) {
			return std::ranges::count_if(
				pickers[picker_]->recents(),
				[](const auto& swatch_) { return swatch_->color().has_value(); }
			);
		};
		const auto before = filled(0uz);
		ASSERT_LT(before, static_cast<std::ptrdiff_t>(pickers[0]->recents().size()));

		const auto pick = [&](const u32 recent_) { mounted->click(Mounted::centerOf(pickers[2]->recents()[recent_])); };
		const auto start = hexOf();
		pick(1u);
		ASSERT_NE(hexOf(), start);
		press(engine::input::key::escape);
		EXPECT_TRUE(shows(start));
		EXPECT_TRUE(line("cancel"));

		// No recent color, so the commit adds one
		mounted->click(Mounted::centerOf(pickers[2]->area()));
		const auto committed = hexOf();
		ASSERT_NE(committed, start);
		press(engine::input::key::enter);
		EXPECT_TRUE(line("commit"));
		mounted->tick();
		for (auto i = 0uz; i < pickers.size(); ++i) {
			EXPECT_EQ(filled(i), before + 1) << i;
		}

		pick(2u);
		ASSERT_NE(hexOf(), committed);
		EXPECT_TRUE(line("change"));
		EXPECT_EQ(filled(0uz), before + 1);

		press(engine::input::key::escape);
		EXPECT_TRUE(shows(committed));
		EXPECT_TRUE(line("cancel"));
		EXPECT_EQ(filled(0uz), before + 1);
	}

	TEST_F(KitLayout, GalleryBuildsEveryPrimitive) {
		using enum InteractiveStateFlagBits;
		using Names = uikit::UikitComponentNames;

		ctx.localSize = math::vec2 { 800.F, 600.F };

		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		mount(gallery);

		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		/* 4 variants x 2 sizes x 5 states, the live tooltip button, the reset button of 84 field rows,
		 * the link button, 4 fold headers, add and remove of the dependent list and 3 icon buttons
		 * 3 clickable chips and, in each of the 2 overflow rows, 6 chips and "+N", 2 chevrons of the component tree,
		 * the 2 words of 4 cascade splits, the eyedropper of 3 color pickers. */
		EXPECT_EQ(count<uikit::ActionButton>(all), 165uz);
		EXPECT_EQ(count<uikit::SegmentGroup>(all), 15uz);
		EXPECT_EQ(count<uikit::Checkbox>(all), 35uz);
		EXPECT_EQ(count<uikit::Toggle>(all), 14uz);
		EXPECT_EQ(count<uikit::Slider>(all), 29uz);
		EXPECT_EQ(count<uikit::RangeSlider>(all), 8uz);
		EXPECT_EQ(countSurfaces(all, { Names::chip }), 2uz);
		EXPECT_EQ(countSurfaces(all, { Names::badge, Names::badgeBad, Names::badgeWarn, Names::badgeOk, Names::badgeInfo }), 5uz);
		EXPECT_EQ(countSurfaces(all, { Names::dot, Names::dotOk, Names::dotWarn, Names::dotBad, Names::dotInfo }), 5uz);
		EXPECT_EQ(countSurfaces(all, { Names::noticeWarn, Names::noticeBad, Names::noticeInfo, Names::noticeGrey }), 4uz);
		EXPECT_EQ(countSurfaces(all, { Names::kbd }), 3uz);
		EXPECT_EQ(countSurfaces(all, { Names::tooltip }), 1uz);

		/* Forced states, in the order the gallery adds them. */
		const auto buttonRows = rowsOf<uikit::ActionButton>(all);
		ASSERT_EQ(buttonRows.size(), 13uz);
		// The last one is no state row, it holds the add and remove buttons of the dependent list
		EXPECT_EQ(buttonRows.back().size(), 2uz);
		for (const auto& row : buttonRows | std::views::take(8)) {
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

		/* 4 states, invalid, clamped and the scrub, then 5 number rows, 5 unit fields, the rejected entry,
		 * 29 vector axes and the mass, the number and the vector of the searched rows,
		 * and the 7 sliders with numbers and 2 for each of the 8 ranges and the 9 directions. */
		EXPECT_EQ(count<uikit::InputFloat>(all), 93uz);
		EXPECT_EQ(count<uikit::InputText>(all), 18uz);
		EXPECT_EQ(count<uikit::FieldLabel>(all), 84uz);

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
		// A field row sizes its control itself, the component tree its search field, the color picker its fields
		auto inRows = Vector<sptr<Widget>> {};
		auto inTree = Vector<sptr<Widget>> {};
		auto inPicker = Vector<sptr<Widget>> {};
		for (const auto& widget : all) {
			if (Cast<uikit::ColorPicker>(widget) != nullptr) {
				collect(widget, inPicker);
			}
			if (Cast<uikit::FieldRow>(widget) != nullptr) {
				collect(widget, inRows);
			}
			if (Cast<editor::ui::ComponentTree>(widget) != nullptr) {
				collect(widget, inTree);
			}
		}

		for (const auto& widget : all) {
			if (
				std::ranges::contains(inRows, widget) ||
				std::ranges::contains(inTree, widget) ||
				std::ranges::contains(inPicker, widget)
			) {
				continue;
			}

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

		/* A field row keeps its height and the control in it is not collapsed. */
		for (const auto& row : allOf<uikit::FieldRow>(all)) {
			EXPECT_GT(row->getLayoutState().layoutSize.y, 0.F);

			auto subtree = Vector<sptr<Widget>> {};
			collect(row, subtree);
			for (const auto& widget : subtree) {
				if (const auto number = Cast<uikit::InputFloat>(widget)) {
					/* In a unit field the frame has the ring room, not the number. */
					const auto framed = countSurfaces(subtree, { Names::unitFieldLine }) != 0uz;
					EXPECT_FLOAT_EQ(number->getContent()->getLayoutState().layoutSize.y, framed ? 28.F : 34.F);

				} else if (const auto text = Cast<uikit::InputText>(widget)) {
					EXPECT_FLOAT_EQ(text->getContent()->getLayoutState().layoutSize.y, 34.F);

				} else if (asAnyInput(widget) != nullptr || Cast<uikit::CodeLink>(widget) != nullptr) {
					EXPECT_GT(widget->getLayoutState().layoutSize.y, 0.F) << widget->getTag();
				}
			}
		}

		/* Every primitive lays out with a height, every row fits the panel. */
		// Without a font the reset glyph has no line height, so neither has the reset button around it.
		auto glyphSized = Vector<sptr<Widget>> {};
		for (const auto& widget : all) {
			if (const auto label = Cast<uikit::FieldLabel>(widget)) {
				glyphSized.emplace_back(label->resetButton());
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
				// In a field row only a layout around a control has a height, the label cell is text
				auto subtree = Vector<sptr<Widget>> {};
				collect(widget, subtree);
				const auto textOnly = std::ranges::contains(inRows, widget) && std::ranges::none_of(
					subtree,
					[](const auto& w_) {
						return Cast<uikit::InputFloat>(w_) != nullptr || Cast<uikit::InputText>(w_) != nullptr;
					}
				);
				if (sized && not textOnly) {
					EXPECT_GT(widget->getLayoutState().layoutSize.y, 0.F);
				}

				EXPECT_LE(widget->getLayoutState().layoutSize.x, 800.F);
			}
		}

		/* The unit tests run without a font: the attributes and the resolved wrap are the net for every control. */
		auto checkedRoots = 0uz;
		for (const auto& widget : all) {
			// A fold header is a button that spans its section and cuts its trailing text
			const auto isFold = Cast<editor::ui::FoldHeader>(widget) != nullptr;
			const auto isShrinkRoot = (Cast<uikit::ActionButton>(widget) != nullptr && not isFold) ||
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

		/* 161 buttons, 35 checkboxes, 14 toggles, 2 chips, 5 badges and 3 kbds. */
		EXPECT_EQ(checkedRoots, 161uz + 35uz + 14uz + 2uz + 5uz + 3uz);
	}

	TEST_F(KitLayout, GalleryShowsEveryFormControl) {
		ctx.localSize = math::vec2 { 800.F, 600.F };
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);

		mount(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		/* 8 form rows, 7 mixed, 7 without value, 14 disabled or read-only and the rejected entry,
		 * then 5 rows in the folds, 4 searched ones and 11 of the vector and dependent sections,
		 * and the 7 sliders with numbers, the 8 ranges and the 4 cascade splits,
		 * and the 12 gradient and 3 swatch rows and the 9 directions. */
		EXPECT_EQ(count<uikit::FieldRow>(all), 100uz);
		EXPECT_EQ(count<uikit::InputSegment>(all), 9uz);
		EXPECT_EQ(count<uikit::InputCheckbox>(all), 5uz);
		EXPECT_EQ(count<uikit::InputSwitch>(all), 6uz);
		EXPECT_EQ(count<uikit::InputDropdown>(all), 10uz);
		EXPECT_EQ(count<uikit::CodeLink>(all), 1uz);

		auto rows = Vector<sptr<Widget>> {};
		std::ranges::copy_if(
			all,
			std::back_inserter(rows),
			[](const auto& w_) { return Cast<uikit::FieldRow>(w_) != nullptr; }
		);
		ASSERT_EQ(rows.size(), 100uz);

		// Only the number starts off its default, so only its label is marked
		const auto form = allOf<uikit::FieldRow>(sectionOf(all, "Form rows"));
		ASSERT_EQ(form.size(), 8uz);
		for (auto i = 0uz; i < 7uz; ++i) {
			const auto input = inputOf(form[i]);
			ASSERT_NE(input, nullptr);
			EXPECT_EQ(input->isChanged(), i == 0uz) << i;

			auto subtree = Vector<sptr<Widget>> {};
			collect(form[i], subtree);
			const auto labels = allOf<uikit::FieldLabel>(subtree);
			ASSERT_EQ(labels.size(), 1uz);
			EXPECT_EQ(hasState(labels[0]->labelText(), InteractiveStateFlagBits::eSelected), i == 0uz) << i;
		}
		EXPECT_EQ(inputOf(form[7]), nullptr);

		// Property rows use the lamp checkbox
		auto lamps = 0uz;
		auto ticks = 0uz;
		for (const auto& widget : sectionOf(all, "Form rows")) {
			if (const auto surface = Cast<uikit::Surface>(widget)) {
				lamps += surface->component == uikit::UikitComponentNames::checkboxLamp;
				ticks += surface->component == uikit::UikitComponentNames::checkboxTick;
			}
		}
		EXPECT_EQ(lamps, 1uz);
		EXPECT_EQ(ticks, 0uz);

		// 6 rows with one input and the intensity row with its unit
		auto mixed = 0uz;
		for (const auto& widget : sectionOf(all, "Mixed")) {
			if (asAnyInput(widget) == nullptr) {
				continue;
			}

			++mixed;
			EXPECT_TRUE((isMixedInput<
				uikit::InputFloat, uikit::InputText, uikit::InputSegment,
				uikit::InputCheckbox, uikit::InputSwitch, uikit::InputDropdown
			>(widget))) << widget->getTag();
		}
		EXPECT_EQ(mixed, 8uz);

		// the segment row names two of its three values
		const auto segments = allOf<uikit::SegmentGroup>(sectionOf(all, "Mixed"));
		ASSERT_EQ(segments.size(), 1uz);
		EXPECT_FLOAT_EQ(segments[0]->getLayoutState().layoutSize.y, editor::ui::editorTokens.size.control);
		const auto& segmentParts = *(*segments[0]->children())[1]->children();
		for (const auto index : { 0uz, 1uz, 2uz }) {
			const auto& layers = *segmentParts[2uz * index + 1uz]->children();
			ASSERT_EQ(layers.size(), 3uz);
			const auto line = Cast<uikit::Surface>((*layers[2]->children())[0]);
			const auto marked = line->component == String { uikit::UikitComponentNames::checkboxMixed };
			EXPECT_EQ(marked, index != 1uz) << index;
		}

		auto missing = 0uz;
		for (const auto& widget : sectionOf(all, "No value")) {
			if (const auto input = asAnyInput(widget)) {
				++missing;
				// enable() lifts a disable(), a missing source stays
				input->enable();
				EXPECT_FALSE(input->isEnabled()) << widget->getTag();
			}
		}
		EXPECT_EQ(missing, 8uz);

		const auto locked = allOf<uikit::FieldRow>(sectionOf(all, "Disabled and read-only"));
		ASSERT_EQ(locked.size(), 14uz);
		auto lockedInputs = 0uz;
		for (auto i = 0uz; i < 14uz; ++i) {
			auto subtree = Vector<sptr<Widget>> {};
			collect(locked[i], subtree);
			for (const auto& widget : subtree) {
				if (const auto input = asAnyInput(widget)) {
					++lockedInputs;
					EXPECT_EQ(input->isEnabled(), i >= 7uz) << i;
					EXPECT_EQ(input->isReadOnly(), i >= 7uz) << i;
				}
			}
		}
		EXPECT_EQ(lockedInputs, 16uz);

		const auto rejected = inputOf(rows[40]);
		ASSERT_NE(rejected, nullptr);
		EXPECT_FALSE(rejected->message().empty());
		EXPECT_FLOAT_EQ(Cast<uikit::InputFloat>(rejected)->value(), 2.F);

		// 6 px between the field border and the message, a row without a message stays 34 px high
		auto parts = Vector<sptr<Widget>> {};
		collect(rows[40], parts);
		const auto message = std::ranges::find_if(parts, [&](const auto& widget_) {
			const auto text = Cast<uikit::Text>(widget_);
			return text != nullptr && text->getText() == rejected->message();
		});
		ASSERT_NE(message, parts.end());

		const auto& field = rejected->getLayoutState();
		const auto& line = (*message)->getLayoutState();
		// Without a font the text has no height, so its first line starts above the room for descenders
		const auto borderBottom = field.layoutOffset.y + field.layoutSize.y - editor::ui::editorTokens.size.fieldRingSpace;
		const auto firstLine = line.layoutOffset.y + line.layoutSize.y - editor::ui::editorTokens.size.fieldTextDescent;
		EXPECT_FLOAT_EQ(firstLine - borderBottom, 6.F);
		EXPECT_FLOAT_EQ(rows[40]->getLayoutState().layoutSize.y, 34.F + line.layoutSize.y);
		EXPECT_FLOAT_EQ(form[0]->getLayoutState().layoutSize.y, 34.F);
	}

	TEST_F(KitLayout, GalleryAreaOpensTheExampleContextMenu) {
		ctx.localSize = math::vec2 { 800.F, 600.F };
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		mount(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto providers = allOf<editor::ui::ContextMenuProvider>(sectionOf(all, "Context menu"));
		ASSERT_EQ(providers.size(), 1uz);

		auto builder = editor::ui::MenuBuilder {};
		auto event = ContextMenuEvent { builder };
		providers.front()->invokeOnContextMenu(event);
		auto menu = sptr<Widget> { builder.construct() };
		mount(menu);
		auto parts = Vector<sptr<Widget>> {};
		collect(menu, parts);

		auto texts = Vector<String> {};
		auto colours = Vector<engine::color> {};
		for (const auto& text : allOf<uikit::Text>(parts)) {
			if (not text->getText().empty()) {
				texts.emplace_back(text->getText());
				colours.emplace_back(text->getStyleAttributes().valueOf<attr::TextStyle::color>());
			}
		}

		const auto expected = Vector<String> {
			"Open", "Enter", "Open in new window", "Rename", "F2", "Duplicate", "Ctrl D", "Find references",
			"CREATE", "Material", "\u203A", "Delete", "Del"
		};
		ASSERT_EQ(texts, expected);
		EXPECT_EQ(count<editor::ui::MenuItem>(parts), 7uz);
		EXPECT_EQ(count<editor::ui::MenuSpacer>(parts), 3uz);
		// Delete wears the danger look
		EXPECT_EQ(colours[11], editor::ui::editorTokens.semantic.dangerText);
	}

	TEST_F(KitLayout, FieldsWithoutValueKeepTheSizeOfFilledOnes) {
		// arrange
		ctx.localSize = math::vec2 { 800.F, 600.F };
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);

		// act
		mount(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		// assert
		const auto inputsOf = [&](const StringView section_) {
			auto inputs = Vector<sptr<Widget>> {};
			for (const auto& widget : sectionOf(all, section_)) {
				if (asAnyInput(widget) != nullptr) {
					inputs.push_back(widget);
				}
			}
			return inputs;
		};
		const auto filled = inputsOf("Form rows");
		const auto missing = inputsOf("No value");

		ASSERT_EQ(filled.size(), 8uz);
		ASSERT_EQ(missing.size(), filled.size());
		// Without a font only a width that ignores the value shows it: number, text and dropdown fill like the segment
		for (const auto i : { 0uz, 1uz, 5uz }) {
			EXPECT_FLOAT_EQ(filled[i]->getLayoutState().layoutSize.x, filled[2]->getLayoutState().layoutSize.x) << i;
		}
		for (auto i = 0uz; i < filled.size(); ++i) {
			const auto expected = filled[i]->getLayoutState().layoutSize;
			const auto actual = missing[i]->getLayoutState().layoutSize;
			EXPECT_FLOAT_EQ(actual.x, expected.x) << i << " " << missing[i]->getTag();
			EXPECT_FLOAT_EQ(actual.y, expected.y) << i << " " << missing[i]->getTag();
		}
	}

	TEST_F(KitLayout, UnitFieldsAreOneFrameAsWideAsANumberField) {
		// arrange
		using Names = uikit::UikitComponentNames;
		const auto& sz = editor::ui::editorTokens.size;
		ctx.localSize = math::vec2 { 800.F, 600.F };
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);

		// act
		mount(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		// assert
		const auto formRows = allOf<uikit::FieldRow>(sectionOf(all, "Form rows"));
		const auto numberWidth = inputOf(formRows[0])->getLayoutState().layoutSize.x;
		auto frames = 0uz;
		for (const auto& line : all) {
			if (not isSurfaceOf(line, Names::unitFieldLine)) {
				continue;
			}

			++frames;
			const auto row = line->parent();
			const auto frame = row->parent();
			EXPECT_FLOAT_EQ(frame->getLayoutState().layoutSize.x, numberWidth);
			EXPECT_FLOAT_EQ(frame->getLayoutState().layoutSize.y, sz.fieldHostHeight);
			EXPECT_FLOAT_EQ((*frame->children())[0]->getLayoutState().layoutSize.y, sz.control);
			const auto& unit = (*row->children())[2]->getLayoutState();
			EXPECT_FLOAT_EQ(line->getLayoutState().layoutSize.x + unit.layoutSize.x, 78.F);

			auto subtree = Vector<sptr<Widget>> {};
			collect(frame, subtree);
			const auto surfaces = std::ranges::count_if(
				subtree,
				[](const auto& widget_) { return isSurfaceOf(widget_, Names::field); }
			);
			EXPECT_EQ(surfaces, 1);
		}
		// Form rows, Mixed, No value and the two locked rows
		EXPECT_EQ(frames, 5uz);
	}

	TEST_F(KitLayout, EveryRowCentresItsControl) {
		ctx.localSize = math::vec2 { 800.F, 8000.F };
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto provider = mount(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		for (const auto& header : allOf<editor::ui::FoldHeader>(all)) {
			Cast<editor::ui::Collapse>(header->parent())->setCollapsed(false);
		}
		ReflowEngine::tick(state, provider, clone(ctx));

		const auto rows = test::allOf<uikit::FieldRow>(gallery);

		auto measured = 0uz;
		EXPECT_EQ(offCentreRows(rows, measured), std::vector<std::string> {});
		EXPECT_GT(measured, 20uz);
	}

	/* No font here, so this compares text boxes: where the glyph ink sits inside them is not covered. */
	TEST_F(KitLayout, FoldHeadersCentreTheirTextsAndLeaveRoomForTheRing) {
		/* The focus ring lies outside the header's surface. */
		constexpr auto ring = 3.F;

		const auto column = make_sptr<uikit::VerticalLayout>();
		auto folds = std::vector<sptr<editor::ui::Collapse>> {};
		auto rows = std::vector<sptr<uikit::FieldRow>> {};
		for (const bool advanced : { false, true }) {
			for (const bool vector : { false, true }) {
				auto fold = advanced ? editor::ui::makeAdvancedFold(1u, "hint") :
					editor::ui::makeSection("Camera", nullptr);
				auto row = vector ?
					uikit::makeFieldRow("Position", uikit::makeInputVec(3u, "m", make_sptr<uikit::Image>())) :
					uikit::makeFieldRow("Projection", uikit::makeInputSegment({ "a", "b" }));
				fold->setContent(clone(row));
				fold->expand();
				column->addChild(clone(fold));
				folds.emplace_back(::hg::move(fold));
				rows.emplace_back(::hg::move(row));
			}
		}

		ctx.localSize = math::vec2 { 400.F, 800.F };
		const auto provider = mount(column);

		for (auto i = 0uz; i < folds.size(); ++i) {
			const auto header = childOf(folds[i], 0uz);
			const auto& surface = childOf(header, 0uz)->getLayoutState();
			const auto middle = surface.layoutOffset.y + surface.layoutSize.y * 0.5F;
			const auto texts = test::allOf<uikit::Text>(header);

			ASSERT_GE(texts.size(), 2uz) << i;
			for (const auto& text : texts) {
				const auto& state = text->getLayoutState();
				EXPECT_NEAR(state.layoutOffset.y + state.layoutSize.y * 0.5F, middle, 0.5F)
					<< i << " " << std::string_view { text->getText() };
			}

			const auto input = paintedSpan(childOf(rows[i]->controlColumn(), 0uz));
			EXPECT_GE(input.x - (surface.layoutOffset.y + surface.layoutSize.y) - ring, 2.F) << i;
		}
	}

	TEST_F(KitLayout, FormRowsKeepTheirSizeOnHoverAndFocus) {
		using enum InteractiveStateFlagBits;
		ctx.localSize = math::vec2 { 800.F, 600.F };
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto provider = mount(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		// A closed fold does not lay out its rows
		for (const auto& header : allOf<editor::ui::FoldHeader>(all)) {
			Cast<editor::ui::Collapse>(header->parent())->setCollapsed(false);
		}
		ReflowEngine::tick(state, provider, clone(ctx));

		auto parts = Vector<sptr<Widget>> {};
		for (const auto& widget : all) {
			if (Cast<uikit::FieldRow>(widget) != nullptr) {
				EXPECT_FLOAT_EQ(widget->getLayoutState().layoutSize.x, 376.F);
				parts.push_back(widget);
				collect(widget, parts);
			}
		}
		auto before = Vector<std::pair<math::vec2, math::vec2>> {};
		for (const auto& part : parts) {
			before.emplace_back(part->getLayoutState().layoutOffset, part->getLayoutState().layoutSize);
		}

		for (const auto& part : parts) {
			part->setStyleState(eHover, true);
			part->setStyleState(eFocus, true);
		}
		ReflowEngine::tick(state, provider, clone(ctx));
		ReflowEngine::tick(state, provider, clone(ctx));

		ASSERT_FALSE(parts.empty());
		for (auto i = 0uz; i < parts.size(); ++i) {
			EXPECT_EQ(parts[i]->getLayoutState().layoutOffset, before[i].first) << parts[i]->getTag();
			EXPECT_EQ(parts[i]->getLayoutState().layoutSize, before[i].second) << parts[i]->getTag();
		}
	}

	TEST_F(KitLayout, DisabledFieldShowsTooltip) {
		using namespace std::chrono_literals;
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		mounted->router.addObserver(service.get());
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto rows = allOf<uikit::FieldRow>(sectionOf(all, "Disabled and read-only"));
		ASSERT_EQ(rows.size(), 14uz);
		auto now = std::chrono::steady_clock::time_point {} + 1000s;

		// The sentence of the tooltip which hovering the row opens
		const auto hoverText = [&](ref<const sptr<uikit::FieldRow>> row_) {
			mounted->hover(Mounted::centerOf(row_));
			service->tick(now);
			service->tick(now + 500ms);

			auto text = String {};
			if (service->isOpen()) {
				auto tooltip = Vector<sptr<Widget>> {};
				collect(mounted->window->layers().back()->host.lock(), tooltip);
				for (const auto& part : allOf<uikit::Text>(tooltip)) {
					text += part->getText();
				}
			}

			mounted->hover(math::vec2 { 799.F, 7999.F });
			now += 10s;
			service->tick(now);
			return text;
		};

		const auto disabled = hoverText(rows[0]);
		const auto readOnly = hoverText(rows[7]);
		EXPECT_FALSE(disabled.empty());
		EXPECT_FALSE(readOnly.empty());
		EXPECT_NE(disabled, readOnly);
		for (auto i = 0uz; i < 14uz; ++i) {
			EXPECT_EQ(hoverText(rows[i]), i < 7uz ? disabled : readOnly) << i;
		}

		mounted->router.removeObserver(service.get());
	}

	TEST_F(KitLayout, GalleryPanelHeadShowsTooltips) {
		using namespace std::chrono_literals;
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		mounted->router.addObserver(service.get());
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto buttons = allOf<uikit::ActionButton>(sectionOf(all, "Panel head"));
		ASSERT_FALSE(buttons.empty());

		mounted->hover(Mounted::centerOf(buttons.front()));
		auto now = std::chrono::steady_clock::time_point {} + 1000s;
		service->tick(now);
		service->tick(now + 500ms);

		ASSERT_TRUE(service->isOpen());
		auto tooltip = Vector<sptr<Widget>> {};
		collect(mounted->window->layers().back()->host.lock(), tooltip);
		auto text = String {};
		for (const auto& part : allOf<uikit::Text>(tooltip)) {
			text += part->getText();
		}
		EXPECT_EQ(text, "Opening source files is not available yet.");

		service->clear();
		mounted->router.removeObserver(service.get());
	}

	TEST_F(KitLayout, CodeLinkCountsOpens) {
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto section = sectionOf(all, "Form rows");
		const auto links = allOf<uikit::CodeLink>(section);
		ASSERT_EQ(links.size(), 1uz);
		const auto shows = [&](const StringView text_) {
			return std::ranges::any_of(
				allOf<uikit::Text>(section),
				[&](const auto& part_) { return part_->getText() == text_; }
			);
		};
		ASSERT_TRUE(shows("Opened 0 times"));

		mounted->click(Mounted::centerOf(links[0]));
		EXPECT_TRUE(shows("Opened 1 time"));

		mounted->click(Mounted::centerOf(links[0]));
		EXPECT_TRUE(shows("Opened 2 times"));
	}

	TEST_F(KitLayout, FieldRowTextsLeaveRoomForDescenders) {
		// arrange
		ctx.localSize = math::vec2 { 400.F, 300.F };
		const auto input = uikit::makeInputFloat("m");
		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 1., 4. });
		input->setValue(2.);
		const auto labelled = uikit::makeFieldRow("Depth"sv, input);
		const auto bare = uikit::makeFieldRow("Depth"sv, sptr<InputBase> {}, make_sptr<uikit::HorizontalLayout>());
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(labelled);
		column->addChild(bare);
		const auto provider = mount(column);
		ReflowEngine::tick(state, provider, clone(ctx));

		// assert
		for (const auto& row : { labelled, bare }) {
			auto subtree = Vector<sptr<Widget>> {};
			collect(row, subtree);
			const auto texts = allOf<uikit::Text>(subtree);
			const auto label = hg::FindIf(texts, [](const auto& text_) { return text_->getText() == "Depth"; });
			ASSERT_NE(label, texts.end());

			// Without a font a line is 0 high, so the box is its padding
			const auto box = (*label)->getLayoutState();
			EXPECT_FLOAT_EQ(box.layoutSize.y, 4.F);
			EXPECT_FLOAT_EQ(
				box.layoutOffset.y + box.layoutSize.y * 0.5F,
				row->getLayoutState().layoutOffset.y + 17.F
			);
			EXPECT_FLOAT_EQ(row->getLayoutState().layoutSize.y, 34.F);
		}

		input->setEditText("9");
		input->updateValueAndValidity(true, true);
		ReflowEngine::tick(state, provider, clone(ctx));
		ReflowEngine::tick(state, provider, clone(ctx));

		const auto message = labelled->messageText();
		ASSERT_FALSE(input->message().empty());
		// 3 above for the gap to the field, 2 below for the descenders
		EXPECT_FLOAT_EQ(message->getLayoutState().layoutSize.y, 5.F);
		EXPECT_FLOAT_EQ(labelled->getLayoutState().layoutSize.y, 34.F + 5.F);
	}

	TEST_F(KitLayout, CodeLinkWithoutIconDoesNotCutItsName) {
		ctx.localSize = math::vec2 { 400.F, 200.F };
		const auto link = uikit::makeCodeLink(uikit::CodeLinkOptions { .file = "Logging.cpp", .line = 12u });
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(link);
		const auto provider = mount(column);

		auto subtree = Vector<sptr<Widget>> {};
		collect(link, subtree);
		const auto texts = allOf<uikit::Text>(subtree);
		const auto name = hg::FindIf(texts, [](const auto& text_) { return text_->getText() == "Logging.cpp"; });
		ASSERT_NE(name, texts.end());

		// The row that clips is the whole control, far higher than a 13 px line with its descenders
		const auto layouts = allOf<uikit::HorizontalLayout>(subtree);
		const auto row = hg::FindIf(layouts, [&](const auto& layout_) {
			return std::ranges::contains(*layout_->children(), sptr<Widget> { *name });
		});
		ASSERT_NE(row, layouts.end());
		EXPECT_FLOAT_EQ((*row)->getLayoutState().layoutSize.y, 28.F);

		const auto inner = (*name)->getLayoutState();
		const auto outer = (*row)->getLayoutState();
		EXPECT_GE(inner.layoutOffset.x, outer.layoutOffset.x);
		EXPECT_GE(inner.layoutOffset.y, outer.layoutOffset.y);
		EXPECT_LE(inner.layoutOffset.x + inner.layoutSize.x, outer.layoutOffset.x + outer.layoutSize.x);
		EXPECT_LE(inner.layoutOffset.y + inner.layoutSize.y, outer.layoutOffset.y + outer.layoutSize.y);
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

	TEST_F(KitLayout, ResetIconsShareOneRightEdge) {
		ctx.localSize = math::vec2 { 400.F, 200.F };

		const auto column = make_sptr<uikit::VerticalLayout>();
		const auto row = [&column](const StringView label_, const f32 textWidth_) {
			auto result = uikit::makeFieldRow(label_, uikit::makeInputFloat());
			// Stands in for the measured text
			result->label()->labelText()->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, textWidth_ });
			column->addChild(result);
			return result;
		};
		const auto shortRow = row("X"sv, 8.F);
		const auto longRow = row("A much longer label"sv, 60.F);

		const auto provider = mount(column);
		ReflowEngine::tick(state, provider, clone(ctx));

		const auto rightOf = [](ref<const sptr<Widget>> widget_) {
			const auto& layout = widget_->getLayoutState();
			return layout.layoutOffset.x + layout.layoutSize.x;
		};
		const auto labelColumn = childOf(childOf(childOf(shortRow, 1uz), 0uz), 0uz);
		EXPECT_FLOAT_EQ(rightOf(shortRow->label()->resetButton()), rightOf(labelColumn));
		EXPECT_FLOAT_EQ(rightOf(longRow->label()->resetButton()), rightOf(labelColumn));

		const auto title = longRow->label()->labelText();
		EXPECT_FLOAT_EQ(title->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 1.F);
		EXPECT_EQ(title->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::end);
	}

	TEST_F(KitLayout, SelectPadsItsTextAndKeepsTheFieldWell) {
		ctx.localSize = math::vec2 { 400.F, 200.F };

		const auto select = editor::ui::makeInputSelect();
		const auto text = uikit::makeInputText();
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(uikit::makeFieldRow("Mesh"sv, select));
		column->addChild(uikit::makeFieldRow("Name"sv, text));

		const auto provider = mount(column);
		ReflowEngine::tick(state, provider, clone(ctx));

		const auto wellOf = [](ref<const sptr<Widget>> input_) {
			const auto host = (*input_->children())[0];
			return (*host->children())[0]->getLayoutState();
		};
		auto parts = Vector<sptr<Widget>> {};
		collect(select, parts);
		const auto texts = allOf<uikit::Text>(parts);
		ASSERT_EQ(texts.size(), 1uz);

		const auto well = wellOf(select);
		const auto& value = texts.front()->getLayoutState();
		const auto padX = editor::ui::editorTokens.size.fieldPadX;
		EXPECT_FLOAT_EQ(value.layoutOffset.x - well.layoutOffset.x, padX);
		EXPECT_FLOAT_EQ(
			well.layoutOffset.x + well.layoutSize.x - (value.layoutOffset.x + value.layoutSize.x),
			padX
		);
		EXPECT_FLOAT_EQ(well.layoutOffset.x, wellOf(text).layoutOffset.x);
		EXPECT_FLOAT_EQ(well.layoutSize.x, wellOf(text).layoutSize.x);
	}

	TEST_F(KitLayout, FieldWithoutUnitKeepsItsGaps) {
		using Names = uikit::UikitComponentNames;
		const auto& t = editor::ui::editorTokens;
		ctx.localSize = math::vec2 { 200.F, 120.F };

		const auto number = uikit::makeInputFloat();
		mountField(number);
		const auto parts = fieldParts(number);
		ASSERT_EQ(parts.row.size(), 5uz);
		EXPECT_TRUE(isSurfaceOf(parts.row[0], Names::fieldPad));
		EXPECT_TRUE(isSurfaceOf(parts.row[2], Names::fieldGap));
		EXPECT_FLOAT_EQ(parts.row[0]->getLayoutState().layoutSize.x, t.size.fieldPadX);
		EXPECT_FLOAT_EQ(parts.row[2]->getLayoutState().layoutSize.x, t.size.fieldGap);
	}

	TEST_F(KitLayout, VectorNumbersFitAPanelRow) {
		// arrange
		using Names = uikit::UikitComponentNames;
		ctx.localSize = math::vec2 { 400.F, 200.F };

		const auto plain = uikit::makeInputVec(3u);
		const auto linked = uikit::makeInputVec(3u, {}, make_sptr<uikit::Image>(ReflowClassList {}, nullptr));
		const auto degrees = uikit::makeInputVec(3u, "\xC2\xB0");
		const auto column = make_sptr<uikit::VerticalLayout>();
		for (const auto& vec : { plain, linked, degrees }) {
			const auto formRow = uikit::makeFieldRow("Position"sv, vec);
			formRow->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 400.F });
			formRow->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, 400.F });
			column->addChild(formRow);
		}

		// act
		const auto provider = mount(column);
		ReflowEngine::tick(state, provider, clone(ctx));

		// assert
		const auto expectWidths = [](ref<const sptr<uikit::InputVec>> vec_, const f32 min_) {
			for (u32 i = 0u; i < 3u; ++i) {
				const auto parts = fieldParts(vec_->axis(i));
				const auto value = std::ranges::find_if(
					parts.row,
					[](const auto& part_) { return hasClass(part_, Names::fieldText); }
				);
				ASSERT_NE(value, parts.row.end());
				EXPECT_GE((*value)->getLayoutState().layoutSize.x, min_) << "axis " << i;
			}
		};
		expectWidths(plain, 44.F);
		expectWidths(linked, 35.F);
		expectWidths(degrees, 38.F);
	}

	TEST_F(KitLayout, VectorRowGeometry) {
		// arrange
		using Names = uikit::UikitComponentNames;
		const auto& t = editor::ui::editorTokens;
		ctx.localSize = math::vec2 { 376.F, 200.F };

		const auto vec = uikit::makeInputVec(3u, "m", make_sptr<uikit::Image>(ReflowClassList {}, nullptr));
		const auto vecRow = uikit::makeFieldRow("Position"sv, vec);
		const auto numberRow = uikit::makeFieldRow("Range"sv, uikit::makeInputFloat("m"));
		const auto column = make_sptr<uikit::VerticalLayout>();
		for (const auto& formRow : { vecRow, numberRow }) {
			formRow->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 376.F });
			formRow->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, 376.F });
			column->addChild(formRow);
		}

		// act
		const auto provider = mount(column);
		ReflowEngine::tick(state, provider, clone(ctx));

		// assert
		const auto boxOf = [](const auto& widget_) {
			const auto& layout = widget_->getLayoutState();
			return math::fvec4 {
				layout.layoutOffset.x, layout.layoutOffset.y,
				layout.layoutSize.x, layout.layoutSize.y
			};
		};
		const auto centerOf = [&](const auto& widget_) {
			const auto box = boxOf(widget_);
			return math::fvec2 { box.x + box.z * 0.5F, box.y + box.w * 0.5F };
		};
		constexpr Array<StringView, 3> tints { Names::vectorTabX, Names::vectorTabY, Names::vectorTabZ };

		auto wells = Vector<math::fvec4> {};
		for (u32 i = 0u; i < 3u; ++i) {
			const auto well = boxOf(fieldParts(vec->axis(i)).well);
			wells.push_back(well);

			auto parts = Vector<sptr<Widget>> {};
			collect(vec->axis(i), parts);
			auto tint = sptr<Widget> {};
			auto letter = sptr<Widget> {};
			for (const auto& part : parts) {
				if (isSurfaceOf(part, tints[i])) {
					tint = part;

				} else if (hasClass(part, Names::vectorTabText)) {
					letter = part;
				}
			}
			ASSERT_NE(tint, nullptr);
			ASSERT_NE(letter, nullptr);

			const auto box = boxOf(tint);
			EXPECT_FLOAT_EQ(box.x, well.x + t.size.border);
			EXPECT_FLOAT_EQ(box.y, well.y + t.size.border);
			EXPECT_FLOAT_EQ(box.w, well.w - 2.F * t.size.border);
			EXPECT_FLOAT_EQ(box.z, t.size.vectorTabWidth);
			EXPECT_FLOAT_EQ(centerOf(letter).x, centerOf(tint).x);
			EXPECT_FLOAT_EQ(centerOf(letter).y, centerOf(tint).y);
			EXPECT_FLOAT_EQ(boxOf(vec->axis(i)->valueText()).x - (box.x + box.z), t.size.fieldPadX);
		}

		for (u32 i = 1u; i < 3u; ++i) {
			EXPECT_GT(wells[i].z, 0.F);
			EXPECT_FLOAT_EQ(wells[i].z, wells[0].z);
			EXPECT_FLOAT_EQ(wells[i].x - (wells[i - 1u].x + wells[i - 1u].z), 2.F * t.size.fieldRingSpace);
		}

		ASSERT_NE(vec->linkButton(), nullptr);
		EXPECT_GT(boxOf(vec->linkButton()).z, 0.F);
		EXPECT_FLOAT_EQ(centerOf(vec->linkButton()).y, wells[0].y + wells[0].w * 0.5F);
		EXPECT_FLOAT_EQ(vecRow->getLayoutState().layoutSize.y, numberRow->getLayoutState().layoutSize.y);
	}

	TEST_F(KitLayout, TabIconSitsOnTheTitlesCentre) {
		auto router = EventRouter {};
		auto stack = make_sptr<uikit::TabStack>(router);
		stack->makeIcon = [](ref<const uikit::PanelId>, ref<const Widget> host_) -> sptr<Widget> {
			return editor::ui::makeIcon("panel.viewport", editor::ui::EditorUiComponentNames::tabIcon, host_);
		};
		const auto id = uikit::PanelId { "kind", "0" };
		stack->addTab(id, "Title", make_sptr<uikit::VerticalLayout>(), None);
		const auto mounted = mountWindow(stack);

		const auto header = stack->headerOf(id);
		ASSERT_NE(header, nullptr);
		auto parts = Vector<sptr<Widget>> {};
		collect(header, parts);
		const auto titles = allOf<uikit::Text>(parts);
		ASSERT_FALSE(titles.empty());

		const sptr<Widget> band = surfaceOf(stack, uikit::UikitComponentNames::tabStack);
		const sptr<Widget> pill = surfaceOf(header, uikit::UikitComponentNames::tab);
		const sptr<Widget> icon = surfaceOf(header, editor::ui::EditorUiComponentNames::tabIcon);
		const sptr<Widget> title = titles.front();
		const auto close = stack->closeButtonOf(id);
		const auto collapse = stack->collapseButtonOf(id);

		for (const auto& box : { band, pill, icon, title, close, collapse }) {
			ASSERT_NE(box, nullptr);
		}

		EXPECT_NEAR(Mounted::centerOf(pill).y, Mounted::centerOf(band).y, 0.5F);
		for (const auto& part : { icon, title, close }) {
			EXPECT_NEAR(Mounted::centerOf(part).y, Mounted::centerOf(pill).y, 0.5F);
		}
	}

	TEST_F(KitLayout, TabCloseSlotKeepsItsWidthWhileHovered) {
		auto router = EventRouter {};
		auto stack = make_sptr<uikit::TabStack>(router);
		const auto first = uikit::PanelId { "kind", "0" };
		const auto second = uikit::PanelId { "kind", "1" };
		stack->addTab(first, "First", make_sptr<uikit::VerticalLayout>(), None);
		stack->addTab(second, "Second", make_sptr<uikit::VerticalLayout>(), None);
		const auto mounted = mountWindow(stack);

		const auto id = stack->activeTab() == std::optional { first } ? second : first;
		const sptr<Widget> close = stack->closeButtonOf(id);
		ASSERT_NE(close, nullptr);
		const auto idle = close->getLayoutState().layoutSize.x;

		mounted->hover(Mounted::centerOf(stack->headerOf(id)));
		mounted->tick();

		auto inSlot = Vector<sptr<Widget>> {};
		collect(close, inSlot);
		const auto glyphs = allOf<uikit::Text>(inSlot);
		ASSERT_EQ(glyphs.size(), 1uz);
		EXPECT_EQ(idle, editor::ui::editorTokens.size.tabSlot);
		EXPECT_EQ(close->getLayoutState().layoutSize.x, idle);
		// no font here, so the glyph has no advance; its padding alone must not eat into the slot
		const auto& pad = glyphs.front()->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
		EXPECT_EQ(pad.x + pad.z, 0.F);
	}

	TEST_F(KitLayout, GallerySwappedRowsStartAtTheSamePlace) {
		// arrange
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		const auto textOf = [&gallery](const StringView text_) -> sptr<uikit::Text> {
			auto all = Vector<sptr<Widget>> {};
			collect(gallery, all);
			for (const auto& text : allOf<uikit::Text>(all)) {
				if (text->getText() == text_) {
					return text;
				}
			}
			return nullptr;
		};
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto rows = allOf<uikit::FieldRow>(sectionOf(all, "Dependent rows"));
		const auto distance = std::ranges::find_if(rows, [](const auto& row_) {
			return row_->label()->labelText()->getText() == "Distance";
		});
		ASSERT_NE(distance, rows.end());
		const auto start = (*distance)->getLayoutState().layoutOffset.y;

		// act
		mounted->click(Mounted::centerOf(textOf("Virtual (VSM)")));
		mounted->tick();

		// assert
		ASSERT_NE(textOf("Not designed yet."), nullptr);
		EXPECT_EQ(textOf("Not designed yet.")->getLayoutState().layoutOffset.y, start);
	}

	TEST_F(KitLayout, GalleryShowsTheCascadeSplitStates) {
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		mount(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		// Focused, mixed, disabled and read-only
		const auto splits = allOf<uikit::CascadeSplit>(sectionOf(all, "Sliders"));
		ASSERT_EQ(splits.size(), 4uz);
		const auto focused = splits[0]->track()->handle(0u)->styleStates() & InteractiveStateFlagBits::eFocus;
		EXPECT_TRUE(static_cast<bool>(focused));
		EXPECT_TRUE(splits[1]->isMixed());
		EXPECT_TRUE(splits[1]->blend()->isMixed());
		EXPECT_FALSE(splits[2]->isEnabled());
		EXPECT_TRUE(splits[3]->isReadOnly());
	}

	TEST_F(KitLayout, GalleryCascadeSplitKeepsItsValue) {
		// arrange
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto splits = allOf<uikit::CascadeSplit>(sectionOf(all, "Dependent rows"));
		ASSERT_EQ(splits.size(), 1uz);
		const auto textOf = [&gallery](const StringView text_) -> sptr<uikit::Text> {
			auto widgets = Vector<sptr<Widget>> {};
			collect(gallery, widgets);
			for (const auto& text : allOf<uikit::Text>(widgets)) {
				if (text->getText() == text_) {
					return text;
				}
			}
			return nullptr;
		};
		auto moved = splits[0]->value();
		moved.borders[1] += 5.F;
		splits[0]->setValue(moved);

		// act
		mounted->click(Mounted::centerOf(textOf("Virtual (VSM)")));
		mounted->tick();
		auto hidden = Vector<sptr<Widget>> {};
		collect(gallery, hidden);
		EXPECT_EQ(allOf<uikit::CascadeSplit>(sectionOf(hidden, "Dependent rows")).size(), 0uz);
		mounted->click(Mounted::centerOf(textOf("Cascaded")));

		// assert
		auto after = Vector<sptr<Widget>> {};
		collect(gallery, after);
		const auto shown = allOf<uikit::CascadeSplit>(sectionOf(after, "Dependent rows"));
		ASSERT_EQ(shown.size(), 1uz);
		EXPECT_EQ(shown[0]->value().borders[1], moved.borders[1]);
	}

	TEST_F(KitLayout, GalleryCascadeSplitWordsMoveTheBlendAndTheBorders) {
		// arrange
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto splits = allOf<uikit::CascadeSplit>(sectionOf(all, "Dependent rows"));
		ASSERT_EQ(splits.size(), 1uz);
		const auto& split = splits[0];
		const auto start = split->value();
		const auto sliders = allOf<uikit::CascadeSplit>(sectionOf(all, "Sliders"));
		ASSERT_FALSE(sliders.empty());
		mounted->router.addObserver(service.get());
		auto now = std::chrono::steady_clock::time_point {};
		const auto expectTooltip = [&](const sptr<uikit::ActionButton>& word_, const StringView text_) {
			mounted->hover(Mounted::centerOf(word_));
			service->tick(now);
			now += std::chrono::milliseconds { 600 };
			service->tick(now);
			ASSERT_TRUE(service->isOpen()) << text_;
			EXPECT_NE(findText(mounted->window->layers().back()->host.lock(), text_), nullptr) << text_;
		};

		// act, assert
		for (const auto& shown : { split, sliders[0] }) {
			expectTooltip(shown->word(false), "Cascades of equal length");
			expectTooltip(shown->word(true), "Short cascades near the camera, long ones far away");
		}
		mounted->router.removeObserver(service.get());
		service->clear();

		// act
		mounted->click(Mounted::centerOf(split->word(true)));
		mounted->tick();

		// assert
		EXPECT_EQ(split->blend()->value(), 1.);
		EXPECT_EQ(split->value().lambda, 1.F);
		EXPECT_LT(split->value().borders[0], start.borders[0]);

		// act
		mounted->click(Mounted::centerOf(split->word(false)));
		mounted->tick();

		// assert
		EXPECT_EQ(split->blend()->value(), 0.);
		EXPECT_GT(split->value().borders[0], start.borders[0]);
	}

	TEST_F(KitLayout, GalleryCascadeSplitFollowsItsRows) {
		// arrange
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto section = sectionOf(all, "Dependent rows");
		const auto splits = allOf<uikit::CascadeSplit>(section);
		ASSERT_EQ(splits.size(), 1uz);
		const auto& split = splits[0];
		const auto cascades = controlOf<uikit::InputFloat>(section, "Cascades");
		const auto range = controlOf<uikit::RangeField>(section, "Distance");
		ASSERT_NE(cascades, nullptr);
		ASSERT_NE(range, nullptr);
		const auto distance = range->number(1u);
		const auto commit = [&mounted](ref<const sptr<uikit::InputFloat>> number_, const StringView text_) {
			commitText(*mounted, number_, text_);
		};
		ASSERT_EQ(shownBorders(split), 3u);

		// act
		commit(cascades, "3");
		commit(distance, "100");

		// assert
		EXPECT_EQ(shownBorders(split), 2u);
		EXPECT_EQ(split->label(3u)->getText(), "100 m");

		// A setter panics on a count or range outside of these, so the fields must not let one through
		for (const auto text : { ""sv, "nan"sv, "inf"sv, "0"sv, "5"sv }) {
			commit(cascades, text);
		}
		for (const auto text : { ""sv, "nan"sv, "inf"sv, "0"sv, "-5"sv, "1001"sv }) {
			commit(distance, text);
		}
		EXPECT_EQ(shownBorders(split), 2u);
		EXPECT_EQ(split->label(3u)->getText(), "100 m");

		// A count has no fraction
		commit(cascades, "3.6");
		EXPECT_EQ(shownBorders(split), 3u);
		EXPECT_EQ(cascades->value(), 4.);
		EXPECT_EQ(cascades->valueText()->getText(), "4");
	}

	TEST_F(KitLayout, GalleryOneCascadeHidesTheSplit) {
		// arrange
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		const auto parts = [&gallery] {
			auto all = Vector<sptr<Widget>> {};
			collect(gallery, all);
			return sectionOf(all, "Dependent rows");
		};
		const auto cascades = controlOf<uikit::InputFloat>(parts(), "Cascades");
		ASSERT_NE(cascades, nullptr);
		const auto before = allOf<uikit::CascadeSplit>(parts());
		ASSERT_EQ(before.size(), 1uz);
		const auto near = String { before[0]->label(0u)->getText() };
		const auto far = String { before[0]->label(4u)->getText() };

		// act
		commitText(*mounted, cascades, "1");

		// assert
		EXPECT_EQ(allOf<uikit::CascadeSplit>(parts()).size(), 0uz);
		mounted->tick();
		const auto rowOf = [&parts](const StringView label_) -> sptr<uikit::FieldRow> {
			for (const auto& row : allOf<uikit::FieldRow>(parts())) {
				if (row->label()->labelText()->getText() == label_) {
					return row;
				}
			}
			return nullptr;
		};
		const auto gapBetween = [](ref<const Widget> upper_, ref<const Widget> lower_) {
			const auto& upper = upper_.getLayoutState();
			return lower_.getLayoutState().layoutOffset.y - upper.layoutOffset.y - upper.layoutSize.y;
		};
		const auto folds = allOf<editor::ui::Collapse>(parts());
		ASSERT_EQ(folds.size(), 1uz);
		const auto distanceRow = rowOf("Distance");
		const auto cascadesRow = rowOf("Cascades");
		ASSERT_NE(distanceRow, nullptr);
		ASSERT_NE(cascadesRow, nullptr);
		// The hidden row leaves no second gap
		EXPECT_FLOAT_EQ(gapBetween(*cascadesRow, *folds[0]), gapBetween(*distanceRow, *cascadesRow));

		// act
		commitText(*mounted, cascades, "3");

		// assert
		const auto after = allOf<uikit::CascadeSplit>(parts());
		ASSERT_EQ(after.size(), 1uz);
		EXPECT_EQ(shownBorders(after[0]), 2u);
		EXPECT_EQ(after[0]->label(0u)->getText(), near);
		EXPECT_EQ(after[0]->label(3u)->getText(), far);
	}

	TEST_F(KitLayout, GalleryInvalidCascadesKeepTheSplit) {
		// arrange
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto section = sectionOf(all, "Dependent rows");
		const auto cascades = controlOf<uikit::InputFloat>(section, "Cascades");
		const auto splits = allOf<uikit::CascadeSplit>(section);
		ASSERT_NE(cascades, nullptr);
		ASSERT_EQ(splits.size(), 1uz);
		ASSERT_TRUE(cascades->message().empty());

		// act
		commitText(*mounted, cascades, "9");

		// assert
		EXPECT_FALSE(cascades->message().empty());
		EXPECT_EQ(cascades->value(), 4.);
		EXPECT_EQ(shownBorders(splits[0]), 3u);
	}

	TEST_F(KitLayout, GalleryEqualDistancesKeepTheSplit) {
		// arrange
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto section = sectionOf(all, "Dependent rows");
		const auto range = controlOf<uikit::RangeField>(section, "Distance");
		const auto splits = allOf<uikit::CascadeSplit>(section);
		ASSERT_NE(range, nullptr);
		ASSERT_EQ(splits.size(), 1uz);
		const auto& split = splits[0];

		// act
		commitText(*mounted, range->number(1u), "5");

		// assert
		EXPECT_EQ(split->label(0u)->getText(), "0");
		EXPECT_EQ(split->label(4u)->getText(), "5 m");

		// act: a low end equal to the high one, which the split refuses
		commitText(*mounted, range->number(0u), "5");

		// assert
		EXPECT_EQ(split->label(0u)->getText(), "0");
		EXPECT_EQ(split->label(4u)->getText(), "5 m");

		// act
		commitText(*mounted, range->number(1u), "50");

		// assert
		EXPECT_EQ(split->label(0u)->getText(), "5");
		EXPECT_EQ(split->label(4u)->getText(), "50 m");
	}

	TEST_F(KitLayout, GalleryShowsSectionsAndVectorRows) {
		// arrange
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);

		// act
		mount(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);

		// assert
		auto folds = Vector<sptr<editor::ui::Collapse>> {};
		for (const auto& header : allOf<editor::ui::FoldHeader>(sectionOf(all, "Sections"))) {
			folds.emplace_back(Cast<editor::ui::Collapse>(header->parent()));
		}
		ASSERT_EQ(folds.size(), 4uz);
		const auto headerOf = [](ref<const sptr<editor::ui::Collapse>> fold_) {
			return Cast<editor::ui::FoldHeader>((*fold_->children())[0]);
		};
		EXPECT_FALSE(folds[0]->isCollapsed());
		EXPECT_TRUE(folds[1]->isCollapsed());
		EXPECT_TRUE(folds[3]->isCollapsed());
		EXPECT_EQ(headerOf(folds[3])->titleText()->getText(), "Advanced \u00B7 2 more");
		auto hidden = Vector<sptr<Widget>> {};
		collect((*folds[3]->children())[1], hidden);
		EXPECT_EQ(allOf<uikit::FieldRow>(hidden).size(), 2uz);
		auto headerTexts = Vector<sptr<Widget>> {};
		collect(headerOf(folds[0]), headerTexts);
		EXPECT_TRUE(std::ranges::any_of(
			allOf<uikit::Text>(headerTexts),
			[](const auto& text_) { return text_->getText() == "3 components"; }
		));

		const auto vectors = allOf<uikit::InputVec>(sectionOf(all, "Vector rows"));
		ASSERT_EQ(vectors.size(), 9uz);
		// Location, rotation, scale, tiling, mixed, no value, read-only, rejected, colour
		EXPECT_NE(vectors[2]->linkButton(), nullptr);
		EXPECT_TRUE(vectors[2]->isLinked());
		EXPECT_EQ(vectors[2]->value(), (math::dvec3 { 1., 2., 3. }));
		auto tiling = Vector<sptr<Widget>> {};
		collect(vectors[3], tiling);
		EXPECT_EQ(allOf<uikit::InputFloat>(tiling).size(), 2uz);
		EXPECT_TRUE(vectors[4]->isMixed());

		// The rejected axis stays rejected while the row ticks, and a valid value clears it
		const auto rows = allOf<uikit::FieldRow>(sectionOf(all, "Vector rows"));
		ASSERT_EQ(rows.size(), 9uz);
		vectors[7]->tick();
		rows[7]->tick();
		EXPECT_TRUE(rows[7]->messageText()->getText().starts_with("Y: "));
		vectors[7]->axis(1u)->setEditText("2");
		vectors[7]->axis(1u)->updateValueAndValidity(true, true);
		vectors[7]->tick();
		rows[7]->tick();
		// The row drops the message text instead of emptying it
		auto rejected = Vector<sptr<Widget>> {};
		collect(rows[7], rejected);
		EXPECT_FALSE(std::ranges::contains(rejected, sptr<Widget> { rows[7]->messageText() }));

		// The unit row has the number and the unit as its inputs: reset takes the unit back
		const auto unitRow = allOf<uikit::FieldRow>(sectionOf(all, "Form rows"))[6];
		auto parts = Vector<sptr<Widget>> {};
		collect(unitRow, parts);
		const auto unit = allOf<uikit::InputDropdown>(parts).front();
		unit->setValue(2u);
		ASSERT_NE(unitRow->label()->resetButton(), nullptr);
		unitRow->label()->resetButton()->onClick();
		EXPECT_EQ(unit->value(), 1u);
	}

	TEST_F(KitLayout, VectorRowsKeepTheirSizeOnHoverAndFocus) {
		using enum InteractiveStateFlagBits;
		// arrange
		ctx.localSize = math::vec2 { 300.F, 4000.F };
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto found = sectionOf(all, "Vector rows");
		ASSERT_FALSE(found.empty());
		const auto section = found.front();

		// act
		const auto provider = mount(sidePanel(section));
		ReflowEngine::tick(state, provider, clone(ctx));
		auto parts = Vector<sptr<Widget>> {};
		collect(section, parts);

		// assert
		const auto rows = allOf<uikit::FieldRow>(parts);
		ASSERT_EQ(rows.size(), 9uz);
		for (const auto& row : rows) {
			EXPECT_GT(row->getLayoutState().layoutSize.x, 0.F);
			EXPECT_LE(row->getLayoutState().layoutSize.x, row->parent()->getLayoutState().layoutSize.x);
			EXPECT_LE(row->getLayoutState().layoutSize.x, 300.F);
		}
		const auto rightOf = [](ref<const sptr<Widget>> widget_) {
			const auto& layout = widget_->getLayoutState();
			return layout.layoutOffset.x + layout.layoutSize.x;
		};
		for (const auto& row : rows) {
			auto inside = Vector<sptr<Widget>> {};
			collect(row, inside);
			for (const auto& field : allOf<uikit::InputFloat>(inside)) {
				EXPECT_GT(field->getLayoutState().layoutSize.x, 0.F);
				EXPECT_LE(rightOf(field), rightOf(row));
			}
		}
		// Location, rotation and scale
		EXPECT_EQ(rows[0]->getLayoutState().layoutSize.x, rows[1]->getLayoutState().layoutSize.x);
		EXPECT_EQ(rows[0]->getLayoutState().layoutSize.x, rows[2]->getLayoutState().layoutSize.x);

		const auto dependent = mountWindow(sidePanel(sectionOf(all, "Dependent rows").front()));
		dependent->tick();
		auto dependentParts = Vector<sptr<Widget>> {};
		collect(sectionOf(all, "Dependent rows").front(), dependentParts);
		const auto dependentRows = allOf<uikit::FieldRow>(dependentParts);
		ASSERT_GT(dependentRows.size(), 1uz);
		for (const auto& row : dependentRows) {
			EXPECT_GT(row->getLayoutState().layoutSize.x, 0.F);
			EXPECT_LE(row->getLayoutState().layoutSize.x, 300.F);
		}

		auto subtree = Vector<sptr<Widget>> {};
		for (const auto& row : rows) {
			subtree.emplace_back(row);
			collect(row, subtree);
		}
		auto before = Vector<std::pair<math::vec2, math::vec2>> {};
		for (const auto& part : subtree) {
			before.emplace_back(part->getLayoutState().layoutOffset, part->getLayoutState().layoutSize);
		}
		for (const auto& part : subtree) {
			part->setStyleState(eHover, true);
			part->setStyleState(eFocus, true);
		}
		ReflowEngine::tick(state, provider, clone(ctx));
		ReflowEngine::tick(state, provider, clone(ctx));

		for (auto i = 0uz; i < subtree.size(); ++i) {
			EXPECT_EQ(subtree[i]->getLayoutState().layoutOffset, before[i].first) << subtree[i]->getTag();
			EXPECT_EQ(subtree[i]->getLayoutState().layoutSize, before[i].second) << subtree[i]->getTag();
		}
	}

	TEST_F(KitLayout, SwitchingTheMethodKeepsSegmentAndValues) {
		// arrange
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		const auto mounted = mountWindow(gallery);
		const auto shown = [&] {
			mounted->tick();
			mounted->tick();
			auto all = Vector<sptr<Widget>> {};
			collect(gallery, all);
			return sectionOf(all, "Dependent rows");
		};

		auto parts = shown();
		const auto segment = allOf<uikit::InputSegment>(parts).front();
		const auto offset = segment->getLayoutState().layoutOffset;
		const auto clickItem = [&](const size_t index_) {
			// The items sit between the spacers of the group's row
			const auto& row = *(*segment->getContent()->children())[1]->children();
			mounted->click(Mounted::centerOf(row[2uz * index_ + 1uz]));
		};

		// act
		clickItem(1uz);
		parts = shown();

		// assert
		EXPECT_EQ(segment->value(), 1u);
		EXPECT_EQ(segment->getLayoutState().layoutOffset, offset);
		auto focusParts = Vector<sptr<Widget>> { segment };
		collect(segment, focusParts);
		EXPECT_TRUE(std::ranges::any_of(focusParts, [](const auto& part_) {
			return static_cast<bool>(part_->styleStates() & InteractiveStateFlagBits::eFocus);
		}));
		// Values typed into the rows of the first method survive switching away and back
		clickItem(0uz);
		parts = shown();
		const auto range = controlOf<uikit::RangeField>(parts, "Distance");
		const auto cascades = controlOf<uikit::InputFloat>(parts, "Cascades");
		ASSERT_NE(range, nullptr);
		ASSERT_NE(cascades, nullptr);
		commitText(*mounted, range->number(0u), "1");
		commitText(*mounted, range->number(1u), "100");
		commitText(*mounted, cascades, "3");
		clickItem(1uz);
		parts = shown();
		EXPECT_EQ(controlOf<uikit::RangeField>(parts, "Distance"), nullptr);
		clickItem(0uz);
		parts = shown();
		EXPECT_EQ(controlOf<uikit::RangeField>(parts, "Distance"), range);
		EXPECT_EQ(range->value().x, 1.);
		EXPECT_EQ(range->value().y, 100.);
		EXPECT_EQ(cascades->value(), 3.);
		EXPECT_GT(range->getLayoutState().layoutSize.y, 0.F);

		// Add and remove a row of the list
		const auto buttonOf = [&](const StringView label_) {
			auto found = sptr<uikit::ActionButton> {};
			for (const auto& button : allOf<uikit::ActionButton>(parts)) {
				auto texts = Vector<sptr<Widget>> {};
				collect(button, texts);
				for (const auto& text : allOf<uikit::Text>(texts)) {
					found = text->getText() == label_ ? button : found;
				}
			}
			return found;
		};
		const auto listed = allOf<uikit::FieldRow>(parts).size();
		ASSERT_NE(buttonOf("Add layer"), nullptr);
		buttonOf("Add layer")->onClick();
		parts = shown();
		EXPECT_EQ(allOf<uikit::FieldRow>(parts).size(), listed + 1uz);
		buttonOf("Remove layer")->onClick();
		parts = shown();
		EXPECT_EQ(allOf<uikit::FieldRow>(parts).size(), listed);
	}

	TEST_F(KitLayout, RightClickOnAVectorOffersAxisResets) {
		// arrange
		// Picking an entry closes its popup
		TestWindowManager::install();
		const auto service = make_sptr<uikit::TooltipService>();
		auto gallery = editor::ui::makeKitGalleryPanel(service);
		mount(gallery);
		auto all = Vector<sptr<Widget>> {};
		collect(gallery, all);
		const auto section = sectionOf(all, "Vector rows");
		const auto providers = allOf<editor::ui::ContextMenuProvider>(section);
		ASSERT_EQ(providers.size(), 1uz);
		auto inside = Vector<sptr<Widget>> {};
		collect(providers.front(), inside);
		const auto vec = allOf<uikit::InputVec>(inside).front();
		// Off its default, or the first reset would prove nothing
		ASSERT_NE(vec->value().y, 0.);

		// act
		auto builder = editor::ui::MenuBuilder {};
		auto event = ContextMenuEvent { builder };
		providers.front()->invokeOnContextMenu(event);
		auto menu = sptr<Widget> { builder.construct() };
		const auto mounted = mountWindow(menu);
		auto parts = Vector<sptr<Widget>> {};
		collect(menu, parts);

		// assert
		auto texts = Vector<String> {};
		for (const auto& text : allOf<uikit::Text>(parts)) {
			if (not text->getText().empty()) {
				texts.emplace_back(text->getText());
			}
		}
		ASSERT_EQ(texts, (Vector<String> { "Reset X", "Reset Y", "Reset Z" }));

		auto commits = 0uz;
		::hg::discard = vec->onInputChange([&commits](ref<const InputChangeEvent> event_) {
			commits += event_.phase == InputChangePhase::eCommit ? 1uz : 0uz;
			return EventResponse::eConsumed;
		});
		const auto before = vec->value();

		mounted->click(Mounted::centerOf(allOf<editor::ui::MenuItem>(parts)[1]));

		EXPECT_EQ(vec->value().y, 0.);
		EXPECT_EQ(vec->value().x, before.x);
		EXPECT_EQ(commits, 1uz);

		// The entry stays enabled at the default, choosing it there changes nothing and commits nothing
		const auto after = vec->value();
		auto again = editor::ui::MenuBuilder {};
		auto second = ContextMenuEvent { again };
		providers.front()->invokeOnContextMenu(second);
		auto reopened = sptr<Widget> { again.construct() };
		const auto remounted = mountWindow(reopened);
		auto entries = Vector<sptr<Widget>> {};
		collect(reopened, entries);

		remounted->click(Mounted::centerOf(allOf<editor::ui::MenuItem>(entries)[1]));

		EXPECT_EQ(vec->value(), after);
		EXPECT_EQ(commits, 1uz);
	}

	TEST_F(KitLayout, GalleryOverflowChipListsTheFoldedChips) {
		checkSampleTree(
			"Overflow row",
			{ "Transform", "Mesh", "Material", "Light", "Camera", "Audio" },
			"Transform",
			"Camera"
		);
	}

	TEST_F(KitLayout, GalleryPanelHeadChipListsTheFoldedComponents) {
		checkSampleTree(
			"Panel head",
			{ "Point Light", "Point Light 2", "Point Light 3", "Point Light 4", "Point Light 5", "Point Light 6" },
			"Point Light",
			"Point Light 6"
		);
	}

	namespace {
		constexpr auto pickerTabs = std::array {
			uikit::ColorPickerTab::eTemperature, uikit::ColorPickerTab::eRgb, uikit::ColorPickerTab::eHsv
		};

		// Left, top, right and bottom of a box
		[[nodiscard]] math::fvec4 edgesOf(ref<const Widget> widget_) {
			const auto& box = widget_.getLayoutState();
			return {
				box.layoutOffset.x, box.layoutOffset.y,
				box.layoutOffset.x + box.layoutSize.x, box.layoutOffset.y + box.layoutSize.y
			};
		}
	}

	/* The colour picker in a window, shown on one of its tabs */
	class ColourPickerLayout : public KitLayout {
	protected:
		struct Shown {
			sptr<uikit::ColorPicker> picker;
			uptr<Mounted> window;
			// The surface of the picker, the text fields and the eyedropper
			sptr<Widget> surface;
			sptr<Widget> pair;
			sptr<Widget> hex;
			sptr<Widget> kelvin;
			sptr<Widget> eyedropper;
			Vector<sptr<uikit::Text>> texts;

		public:
			[[nodiscard]] sptr<uikit::Text> text(const StringView text_) const {
				const auto found = hg::FindIf(texts, [&](const auto& it_) { return it_->getText() == text_; });
				return found != texts.end() ? *found : nullptr;
			}

			// The part of the row of the letter, the given number of places behind it
			[[nodiscard]] sptr<Widget> behind(const StringView letter_, const std::size_t places_) const {
				const auto letter = text(letter_);
				const auto& row = *letter->parent()->children();
				auto at = 0uz;
				while (row[at] != letter) {
					++at;
				}
				return row[at + places_];
			}
		};

	protected:
		[[nodiscard]] Shown show(const uikit::ColorPickerTab tab_) {
			using Names = uikit::UikitComponentNames;

			auto result = Shown {};
			result.picker = uikit::makeColorPicker(
				{
					.recent = make_sptr<uikit::RecentColors>(),
					.eyedropperIcon = [](ref<const Widget> button_) {
						return editor::ui::makeIcon(
							"picker.eyedropper"sv,
							editor::ui::EditorUiComponentNames::iconButtonGlyph,
							button_
						);
					}
				}
			);
			// As window content the picker would fill the window, a column leaves it its own height
			auto host = make_sptr<uikit::VerticalLayout>();
			host->addChild(result.picker);
			result.window = mountWindow(host);
			result.picker->setTab(tab_);
			result.window->tick();
			result.window->tick();

			const auto root = sptr<Widget> { result.picker };
			result.surface = surfaceOf(root, Names::colorPicker);
			result.pair = surfaceOf(root, Names::colorSwatchPair);
			result.hex = surfaceOf(result.picker->hexField(), Names::field);
			result.kelvin = surfaceOf(result.picker->kelvinField(), Names::field);
			result.eyedropper = surfaceOf(root, Names::colorPickerEyedropper);

			auto all = Vector<sptr<Widget>> {};
			collect(root, all);
			result.texts = allOf<uikit::Text>(all);
			return result;
		}

		// Every part the page of the tab should have is there and has a height, so no test passes on an empty page
		static void assertPage(ref<const Shown> shown_, const uikit::ColorPickerTab tab_) {
			using Names = uikit::UikitComponentNames;

			const auto there = [](ref<const sptr<Widget>> part_, const StringView what_) {
				ASSERT_NE(part_, nullptr) << what_;
				EXPECT_GT(edgesOf(*part_).w - edgesOf(*part_).y, 0.F) << what_;
			};
			const auto words = [&](const StringView text_) { there(shown_.text(text_), text_); };

			ASSERT_NE(shown_.picker, nullptr);
			ASSERT_NO_FATAL_FAILURE(there(shown_.surface, "picker"));
			ASSERT_NO_FATAL_FAILURE(there(shown_.pair, "pair"));
			ASSERT_NO_FATAL_FAILURE(there(shown_.hex, "hex"));
			ASSERT_NO_FATAL_FAILURE(there(shown_.kelvin, "kelvin"));
			ASSERT_NO_FATAL_FAILURE(there(shown_.eyedropper, "eyedropper"));
			ASSERT_NO_FATAL_FAILURE(words("RECENT"));

			ASSERT_GE(shown_.picker->recents().size(), 2uz);
			for (const auto& swatch : shown_.picker->recents()) {
				ASSERT_NO_FATAL_FAILURE(there(swatch, "recent"));
			}

			if (tab_ != uikit::ColorPickerTab::eRgb) {
				ASSERT_NO_FATAL_FAILURE(there(shown_.picker->area(), "area"));
				ASSERT_NE(shown_.picker->bar(), nullptr);
				ASSERT_FALSE(shown_.picker->bar()->children()->empty());
				ASSERT_NO_FATAL_FAILURE(there((*shown_.picker->bar()->children())[0], "bar"));
			}

			if (tab_ == uikit::ColorPickerTab::eTemperature) {
				for (const auto* const caption : { "1900 K candle", "5600 K day", "10 000 K sky" }) {
					ASSERT_NO_FATAL_FAILURE(words(caption));
				}
				return;
			}

			for (auto i = 0u; i < 3u; ++i) {
				ASSERT_NE(shown_.picker->number(i), nullptr) << i;
				ASSERT_NO_FATAL_FAILURE(there(surfaceOf(shown_.picker->number(i), Names::field), "number"));
			}

			const auto rgb = tab_ == uikit::ColorPickerTab::eRgb;
			for (const auto* const letter : rgb ?
					std::array { "R", "G", "B" } :
					std::array { "H", "S", "V" }) {
				ASSERT_NO_FATAL_FAILURE(words(letter));
				if (rgb) {
					ASSERT_NO_FATAL_FAILURE(there(surfaceOf(shown_.behind(letter, 2uz), Names::sliderBar), letter));
				}
			}
		}
	};

	TEST_F(ColourPickerLayout, DisabledEyedropperHasADimmedGlyph) {
		const auto shown = show(uikit::ColorPickerTab::eRgb);
		ASSERT_NE(shown.eyedropper, nullptr);

		const auto& parts = *shown.eyedropper->parent()->children();
		ASSERT_EQ(parts.size(), 2uz);
		const auto glyph = hg::Cast<uikit::Surface>(parts[1]);
		ASSERT_NE(glyph, nullptr);
		EXPECT_EQ(
			glyph->getStyleAttributes().valueOf<attr::PaintStyle::tint>(),
			editor::ui::dimmed(editor::ui::editorTokens.coal.n9)
		);
	}

	TEST_F(ColourPickerLayout, MessageStartsWithTheHexRowAndWraps) {
		const auto shown = show(uikit::ColorPickerTab::eHsv);
		const auto field = shown.picker->hexField();
		auto reason = String { "No." };
		field->check = [&reason](const StringView) {
			return reason;
		};

		// The text which shows the reason after it was refused
		const auto refused = [&shown, &field, &reason] {
			auto& router = shown.window->router;
			router.blur(shown.window->window);
			router.focus(shown.window->window, field);
			router.route(shown.window->window, engine::input::event::TextInputEvent { String { "zz" }, false });
			router.blur(shown.window->window);
			shown.window->tick();
			shown.window->tick();

			auto all = Vector<sptr<Widget>> {};
			collect(shown.picker, all);
			const auto texts = allOf<uikit::Text>(all);
			const auto found = hg::FindIf(texts, [&](const auto& it_) { return it_->getText().starts_with(reason); });
			return found != texts.end() ? *found : nullptr;
		};

		reason = "This is not a color which the picker can read, so type six hex digits, for example #FFE1BD.";
		const auto message = refused();
		ASSERT_NE(message, nullptr);

		const auto outer = edgesOf(*shown.surface);
		const auto box = edgesOf(*message);
		EXPECT_FLOAT_EQ(outer.z - outer.x, 250.F);
		EXPECT_FLOAT_EQ(box.x - outer.x, 13.F);
		// Without a font a text has no size, so the width of its column and its wrap are all which can be checked
		EXPECT_FLOAT_EQ(edgesOf(*message->parent()).z, outer.z - 13.F);
		EXPECT_EQ(message->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eWrap);
		// Below the row with the hex field
		EXPECT_GE(box.y, edgesOf(*shown.hex).w);
		EXPECT_LE(box.w, outer.w);
	}

	TEST_F(ColourPickerLayout, ColourPickerTabsKeepTheirHeight) {
		auto height = Opt<f32> {};
		for (const auto tab : pickerTabs) {
			const auto shown = show(tab);
			ASSERT_NO_FATAL_FAILURE(assertPage(shown, tab));
			const auto outer = edgesOf(*shown.surface);
			EXPECT_FLOAT_EQ(outer.z - outer.x, 250.F);
			if (height != None) {
				EXPECT_FLOAT_EQ(outer.w - outer.y, *height);
			}
			height = outer.w - outer.y;

			auto all = Vector<sptr<Widget>> {};
			collect(shown.picker, all);
			for (const auto& surface : allOf<uikit::Surface>(all)) {
				const auto box = edgesOf(*surface);
				if (box.z <= box.x || box.w <= box.y) {
					continue;
				}

				EXPECT_GE(box.x, outer.x) << surface->component;
				EXPECT_GE(box.y, outer.y) << surface->component;
				EXPECT_LE(box.z, outer.z) << surface->component;
				EXPECT_LE(box.w, outer.w) << surface->component;
			}
		}
	}

	TEST_F(ColourPickerLayout, ColourPickerEdgesLineUp) {
		for (const auto tab : pickerTabs) {
			const auto shown = show(tab);
			ASSERT_NO_FATAL_FAILURE(assertPage(shown, tab));
			const auto outer = edgesOf(*shown.surface);
			const auto left = [&](ref<const Widget> part_, ptr<const char> what_) {
				EXPECT_NEAR(edgesOf(part_).x - outer.x, 13.F, 0.01F) << what_ << " " << static_cast<u32>(tab);
			};
			const auto right = [&](ref<const Widget> part_, ptr<const char> what_) {
				EXPECT_NEAR(outer.z - edgesOf(part_).z, 13.F, 0.01F) << what_ << " " << static_cast<u32>(tab);
			};

			// The column of the picker holds the tabs first, inside their inset
			const auto column = (*shown.surface->parent()->children())[1];
			const auto tabs = (*(*column->children())[0]->children())[0];
			left(*tabs, "tabs");
			right(*tabs, "tabs");
			left(*shown.pair, "pair");
			right(*shown.kelvin, "kelvin");
			left(*shown.text("RECENT"), "recent");
			left(*shown.picker->recents()[0], "first recent");
			EXPECT_NEAR(outer.w - edgesOf(*shown.eyedropper).w, 13.F, 0.01F) << "bottom " << static_cast<u32>(tab);

			if (tab == uikit::ColorPickerTab::eRgb) {
				for (const auto* const letter : { "R", "G", "B" }) {
					left(*shown.text(letter), letter);
				}
				for (auto i = 0u; i < 3u; ++i) {
					ASSERT_NE(shown.picker->number(i), nullptr);
					right(*surfaceOf(shown.picker->number(i), uikit::UikitComponentNames::field), "number");
				}
				continue;
			}

			const auto area = shown.picker->area();
			const auto bar = shown.picker->bar();
			ASSERT_NE(area, nullptr);
			ASSERT_NE(bar, nullptr);
			left(*area, "area");
			right(*area, "area");
			left(*(*bar->children())[0], "bar");
			right(*(*bar->children())[0], "bar");
			if (tab == uikit::ColorPickerTab::eHsv) {
				left(*shown.text("H"), "H");
				right(*surfaceOf(shown.picker->number(2u), uikit::UikitComponentNames::field), "V");

			} else {
				left(*shown.text("1900 K candle"), "first caption");
				// Without a font a caption has no width, so its row stands for the right end
				right(*shown.text("10 000 K sky")->parent(), "captions");
			}
		}
	}

	TEST_F(ColourPickerLayout, ColourPickerKeepsItsGaps) {
		using Names = uikit::UikitComponentNames;

		for (const auto tab : pickerTabs) {
			const auto shown = show(tab);
			ASSERT_NO_FATAL_FAILURE(assertPage(shown, tab));
			const auto column = (*shown.surface->parent()->children())[1];
			const auto tabs = edgesOf(*(*(*column->children())[0]->children())[0]);
			const auto well = [&](const u32 index_) {
				return edgesOf(*surfaceOf(shown.picker->number(index_), Names::field));
			};
			const auto recent = edgesOf(*shown.text("RECENT"));
			const auto& recents = shown.picker->recents();

			EXPECT_FLOAT_EQ(edgesOf(*shown.hex).x - edgesOf(*shown.pair).z, 8.F);
			EXPECT_FLOAT_EQ(edgesOf(*shown.kelvin).x - edgesOf(*shown.hex).z, 8.F);
			EXPECT_FLOAT_EQ(edgesOf(*shown.eyedropper).y - recent.w, 6.F);
			EXPECT_FLOAT_EQ(edgesOf(*recents[0]).y - recent.w, 9.F);
			EXPECT_FLOAT_EQ(edgesOf(*recents[1]).x - edgesOf(*recents[0]).z, 5.F);
			EXPECT_FLOAT_EQ(edgesOf(*shown.eyedropper).x - edgesOf(*recents.back()).z, 5.F);

			if (tab == uikit::ColorPickerTab::eRgb) {
				ASSERT_NE(shown.picker->number(0u), nullptr);
				EXPECT_FLOAT_EQ(well(0u).y - tabs.w, 10.F);
				EXPECT_FLOAT_EQ(well(1u).y - well(0u).w, 8.F);
				EXPECT_FLOAT_EQ(well(2u).y - well(1u).w, 8.F);
				for (const auto* const letter : { "R", "G", "B" }) {
					const auto track = surfaceOf(shown.behind(letter, 2uz), Names::sliderBar);
					ASSERT_NE(track, nullptr);
					EXPECT_FLOAT_EQ(edgesOf(*track).x - edgesOf(*shown.text(letter)).z, 8.F) << letter;
				}
				continue;
			}

			ASSERT_NE(shown.picker->area(), nullptr);
			ASSERT_NE(shown.picker->bar(), nullptr);
			const auto area = edgesOf(*shown.picker->area());
			const auto bar = edgesOf(*(*shown.picker->bar()->children())[0]);
			EXPECT_FLOAT_EQ(bar.w - bar.y, 12.F);
			EXPECT_FLOAT_EQ(area.y - tabs.w, 10.F);
			EXPECT_FLOAT_EQ(bar.y - area.w, 10.F);

			if (tab == uikit::ColorPickerTab::eTemperature) {
				EXPECT_FLOAT_EQ(edgesOf(*shown.text("5600 K day")).y - bar.w, 6.F);
				continue;
			}

			EXPECT_FLOAT_EQ(well(0u).y - bar.w, 10.F);
			EXPECT_FLOAT_EQ(edgesOf(*shown.hex).y - well(0u).w, 10.F);
			EXPECT_FLOAT_EQ(recent.y - edgesOf(*shown.hex).w, 10.F);
			EXPECT_FLOAT_EQ(well(0u).x - edgesOf(*shown.text("H")).z, 8.F);
			EXPECT_FLOAT_EQ(edgesOf(*shown.text("S")).x - well(0u).z, 8.F);
			EXPECT_FLOAT_EQ(edgesOf(*shown.text("V")).x - well(1u).z, 8.F);
		}
	}

	TEST_F(ColourPickerLayout, ColourPickerTextsLeaveRoomForDescenders) {
		for (const auto tab : pickerTabs) {
			const auto shown = show(tab);
			ASSERT_NO_FATAL_FAILURE(assertPage(shown, tab));
			auto checked = 0uz;
			for (const auto* const words : {
					"RECENT", "R", "G", "B", "H", "S", "V", "1900 K candle", "5600 K day", "10 000 K sky"
				}) {
				const auto text = shown.text(words);
				if (text == nullptr) {
					continue;
				}

				++checked;
				// Without a font a line is 0 high, so the box is its padding
				const auto box = edgesOf(*text);
				const auto& padding = text->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
				EXPECT_GE(padding.w, editor::ui::editorTokens.size.fieldTextDescent) << words;
				EXPECT_GE(box.w - box.y, padding.y + padding.w) << words;
				const auto row = edgesOf(*text->parent());
				EXPECT_GE(box.y, row.y) << words;
				EXPECT_LE(box.w, row.w) << words;
			}
			EXPECT_GE(checked, 4uz);
		}
	}

	TEST_F(ColourPickerLayout, ColourPickerRowsAreCentred) {
		using Names = uikit::UikitComponentNames;

		const auto middle = [](ref<const sptr<Widget>> part_) {
			const auto span = paintedSpan(part_);
			return (span.x + span.y) * 0.5F;
		};
		const auto boxMiddle = [](ref<const sptr<Widget>> part_) {
			const auto box = edgesOf(*part_);
			return (box.y + box.w) * 0.5F;
		};

		for (const auto tab : pickerTabs) {
			const auto shown = show(tab);
			ASSERT_NO_FATAL_FAILURE(assertPage(shown, tab));
			EXPECT_NEAR(middle(shown.picker->hexField()), middle(shown.pair), 0.5F);
			EXPECT_NEAR(middle(shown.picker->kelvinField()), middle(shown.pair), 0.5F);
			for (const auto& swatch : shown.picker->recents()) {
				EXPECT_NEAR(middle(swatch), middle(shown.eyedropper), 0.5F);
			}

			const auto button = shown.eyedropper->parent();
			const auto outer = edgesOf(*button);
			const auto glyph = edgesOf(*(*button->children())[1]);
			EXPECT_FLOAT_EQ(glyph.x - outer.x, outer.z - glyph.z);
			EXPECT_FLOAT_EQ(glyph.y - outer.y, outer.w - glyph.w);
			EXPECT_FLOAT_EQ(glyph.z - glyph.x, 14.F);

			if (tab == uikit::ColorPickerTab::eRgb) {
				auto i = 0u;
				for (const auto* const letter : { "R", "G", "B" }) {
					const auto number = shown.picker->number(i++);
					ASSERT_NE(number, nullptr);
					const auto track = surfaceOf(shown.behind(letter, 2uz), Names::sliderBar);
					ASSERT_NE(track, nullptr);
					EXPECT_NEAR(boxMiddle(shown.text(letter)), middle(number), 0.5F) << letter;
					EXPECT_NEAR(boxMiddle(track), middle(number), 0.5F) << letter;
				}

			} else if (tab == uikit::ColorPickerTab::eHsv) {
				auto i = 0u;
				for (const auto* const letter : { "H", "S", "V" }) {
					const auto number = shown.picker->number(i++);
					ASSERT_NE(number, nullptr);
					EXPECT_NEAR(boxMiddle(shown.text(letter)), middle(number), 0.5F) << letter;
				}
			}
		}
	}

	TEST_F(ColourPickerLayout, ColourPickerNumbersKeepTheirPlaces) {
		using Names = uikit::UikitComponentNames;

		const auto shown = show(uikit::ColorPickerTab::eHsv);
		ASSERT_NO_FATAL_FAILURE(assertPage(shown, uikit::ColorPickerTab::eHsv));
		const auto wells = [&] {
			auto result = std::array<math::fvec4, 3> {};
			for (auto i = 0u; i < 3u; ++i) {
				result[i] = edgesOf(*surfaceOf(shown.picker->number(i), Names::field));
			}
			return result;
		};
		const auto before = wells();

		// Without a font no text has a width, so one value gets a width which still fits its cell
		auto all = Vector<sptr<Widget>> {};
		collect(shown.picker->number(0u), all);
		const auto texts = allOf<uikit::Text>(all);
		ASSERT_FALSE(texts.empty());
		texts.front()->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 30.F });
		shown.window->tick();
		shown.window->tick();

		const auto after = wells();
		for (auto i = 0u; i < 3u; ++i) {
			EXPECT_NEAR(after[i].x, before[i].x, 0.01F) << i;
			EXPECT_NEAR(after[i].z - after[i].x, after[0].z - after[0].x, 0.01F) << i;
		}
	}

	TEST_F(ColourPickerLayout, ColourPickerRingsAreNotCut) {
		using Names = uikit::UikitComponentNames;

		const auto ringSize = editor::ui::editorTokens.size.sliderHandleRing;
		const auto fieldRing = editor::ui::editorTokens.size.fieldRingSpace;
		// Every row, column, grid and box cuts at its own box, a stack and a track do not
		const auto expectRing = [](
			ref<const sptr<Widget>> part_,
			const f32 ring_,
			ref<const Widget> picker_,
			const auto what_
		) {
			const auto inner = edgesOf(*part_);
			for (auto parent = part_->parent(); parent != nullptr && parent.get() != &picker_; parent = parent->parent()) {
				if (Cast<uikit::HorizontalLayout>(parent) == nullptr && Cast<uikit::VerticalLayout>(parent) == nullptr &&
					!parent->getTag().starts_with("UniformGridPanel")) {
					continue;
				}

				const auto outer = edgesOf(*parent);
				EXPECT_GE(inner.x - ring_, outer.x) << what_ << parent->getTag();
				EXPECT_GE(inner.y - ring_, outer.y) << what_ << parent->getTag();
				EXPECT_LE(inner.z + ring_, outer.z) << what_ << parent->getTag();
				EXPECT_LE(inner.w + ring_, outer.w) << what_ << parent->getTag();
			}
		};

		for (const auto tab : pickerTabs) {
			const auto shown = show(tab);
			ASSERT_NO_FATAL_FAILURE(assertPage(shown, tab));
			const auto& recents = shown.picker->recents();
			for (const auto& swatch : { recents.front(), recents.back() }) {
				expectRing(swatch, ringSize, *shown.picker, "swatch ");
			}
			expectRing(shown.hex, fieldRing, *shown.picker, "hex ");
			expectRing(shown.kelvin, fieldRing, *shown.picker, "kelvin ");
			for (auto i = 0u; i < 3u && tab != uikit::ColorPickerTab::eTemperature; ++i) {
				expectRing(
					surfaceOf(shown.picker->number(i), Names::field),
					fieldRing,
					*shown.picker,
					"number "
				);
			}

			if (tab == uikit::ColorPickerTab::eRgb) {
				continue;
			}

			const auto area = shown.picker->area();
			const auto bar = shown.picker->bar();
			ASSERT_NE(area, nullptr);
			ASSERT_NE(bar, nullptr);
			for (const auto& corner : {
					math::dvec2 { 0., 0. }, math::dvec2 { 1., 0. }, math::dvec2 { 0., 1. }, math::dvec2 { 1., 1. }
				}) {
				area->setAreaPosition(corner);
				area->setStyleState(InteractiveStateFlagBits::eFocus, true);
				shown.window->tick();
				const auto handle = surfaceOf(area, Names::colorAreaHandle);
				ASSERT_NE(handle, nullptr);
				expectRing(handle, ringSize, *shown.picker, "area ");
			}
			for (const auto end : { 0., 1. }) {
				bar->setPosition(0u, end);
				shown.window->tick();
				expectRing(bar->handle(0u), ringSize, *shown.picker, "bar ");
			}
		}
	}
}
