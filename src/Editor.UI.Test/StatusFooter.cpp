#include "pch.h"

/**/

#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Engine.Common/__macro.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>

import Editor.UI;
import Editor.UI.View;
import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		namespace fs = std::filesystem;

		struct StatusFooter :
			public testing::Test {
			fs::path dir;
			UiQueue queue;
			NotificationCenter center { queue };
			PanelRegistry registry;
			ReflowState state;
			LayoutContext ctx {
				.localOffset = math::vec2 { 0.F },
				.localSize = math::vec2 { 800.F, 320.F },
				.localScale = 1.F
			};
			sptr<Window> window;
			uptr<editor::ui::EditorShell> shell;

			[[nodiscard]] static ref<WindowManager> router() { return *WindowManager::get(); }

			void tick() { ReflowEngine::tick(state, window, clone(ctx)); }

			void SetUp() override {
				static auto counter = 0;
				dir = fs::temp_directory_path() / std::format("hg-status-footer-{}-{}", std::chrono::steady_clock::now().time_since_epoch().count(), counter++);
				fs::create_directories(dir);
				::hg::test::TestWindowManager::install();

				for (const auto* id : { "editor.scene-hierarchy", "editor.properties" }) {
					registry.add(
						PanelKind {
							.id = id,
							.title = id,
							.rendersScene = false,
							.tool = true,
							.make = [](ref<const PanelId>, StringView) -> sptr<Widget> { return make_sptr<Paint>(); },
							.saveState = {}
						}
					);
				}

				window = make_sptr<Window>();
				window->setClientSize(math::vec2 { 800.F, 320.F });
				router().registerWindow(window);
				shell = make_uptr<editor::ui::EditorShell>(
					router(),
					registry,
					center,
					queue,
					make_sptr<TooltipService>(),
					dir / "shell.yaml"
				);
				shell->mount(window);
				shell->switchProject("a");
				tick();
			}

			void TearDown() override {
				shell.reset();
				router().unregisterWindow(window.get());
				window.reset();
				WindowManager::destroy();
				auto ec = std::error_code {};
				fs::remove_all(dir, ec);
			}

			[[nodiscard]] sptr<Widget> root() const { return window->children()->back(); }

			template <class T_>
			[[nodiscard]] sptr<T_> named(const StringView name_) const {
				if (auto hit = find<T_>(root(), name_)) {
					return hit;
				}

				for (const auto& layer : window->layers()) {
					const auto host = layer->host.lock();
					if (host == nullptr) {
						continue;
					}

					if (auto hit = find<T_>(static_cast<sptr<Widget>>(host), name_)) {
						return hit;
					}
				}

				return nullptr;
			}

			void click(ref<const sptr<Widget>> widget_) {
				const auto& layout = widget_->getLayoutState();
				const auto at = math::ivec2 {
					static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x * 0.5F),
					static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y * 0.5F)
				};
				router().route(window, engine::input::event::MouseButtonEvent { at, 1u, true, 0u });
				router().route(window, engine::input::event::MouseButtonEvent { at, 1u, false, 0u });
				tick();
			}

			void post(sptr<NoticeProgress> progress_ = nullptr) {
				center.post(
					Notice {
						.id = 0uLL, .severity = progress_ == nullptr ? NoticeSeverity::eError : NoticeSeverity::eInfo, .origin = progress_ == nullptr ? NoticeOrigin::eBackground : NoticeOrigin::eUser, .title = "Export", .description = "d",
						.actions = {}, .progress = ::hg::move(progress_), .group = {}, .posted = std::chrono::steady_clock::now()
					}
				);
				queue.drain();
				tick();
			}
		};

	}

	TEST_F(StatusFooter, RebuildsDoNotGrowTheHookChain) {
		const auto base = center.subscriberCount();
		for (auto i = 0; i < 5; ++i) {
			auto footer = editor::ui::StatusFooter::make(router(), window, center);
			EXPECT_EQ(center.subscriberCount(), base + 1uz);
		}

		EXPECT_EQ(center.subscriberCount(), base);

		const auto first = editor::ui::StatusFooter::make(router(), window, center);
		const auto second = editor::ui::StatusFooter::make(router(), window, center);
		EXPECT_EQ(center.subscriberCount(), base + 2uz);
		post();
		EXPECT_EQ(center.unread(), 1u);
	}

	TEST_F(StatusFooter, ShowsUnreadCount) {
		const auto label = named<Text>("footer-unread");
		ASSERT_NE(label, nullptr);
		post();
		post();
		EXPECT_EQ(center.unread(), 2u);
		EXPECT_NE(label->getText().find('2'), string::npos);
	}

	TEST_F(StatusFooter, ClickOpensHistoryAndMarksRead) {
		post();
		const auto button = named<ActionButton>("footer-history");
		const auto label = named<Text>("footer-unread");
		ASSERT_NE(button, nullptr);
		ASSERT_NE(label, nullptr);
		EXPECT_FALSE(router().hasOpenPopup(window.get()));
		click(button);
		EXPECT_TRUE(router().hasOpenPopup(window.get()));
		EXPECT_EQ(center.unread(), 0u);
		EXPECT_EQ(label->getText().find('1'), string::npos);
	}

	TEST_F(StatusFooter, FooterUsesFooterText) {
		for (const auto name : { "footer-progress", "footer-unread" }) {
			const auto label = named<Text>(name);
			ASSERT_NE(label, nullptr) << name;
			const auto& classes = label->getStaticClassList();
			EXPECT_TRUE(
				std::ranges::any_of(
					classes,
					[](const auto& entry_) {
						return std::visit([](const auto& v_) { return StringView { v_ } == EditorUiComponentNames::statusFooterText; }, entry_);
					}
				)
			) << name;
		}
	}

	TEST_F(StatusFooter, DividerSitsOnTopEdgeAndLabelsAreCentred) {
		shell->unmount();
		shell->setRootWrap(
			[](mref<sptr<Widget>> content_) -> sptr<Widget> {
				auto themes = Vector<engine::reflow::theming::Theme> {};
				themes.emplace_back(editor::ui::makeEditorTheme({}));
				auto provider = make_sptr<ThemeProvider>();
				provider->setChild(::hg::move(content_));
				provider->setProviderThemes(::hg::move(themes));
				provider->cascadeContextChange(false);
				return provider;
			}
		);
		shell->mount(window);
		shell->switchProject("a");
		tick();

		const auto footer = named<Widget>("status-footer");
		const auto unread = named<Text>("footer-unread");
		ASSERT_NE(footer, nullptr);
		ASSERT_NE(unread, nullptr);
		const auto& band = footer->getLayoutState();
		EXPECT_FLOAT_EQ(band.layoutSize.y, 26.F);

		auto divider = sptr<Widget> { nullptr };
		for (const auto& child : *footer->children()) {
			const auto surface = Cast<Surface>(child);
			if (surface != nullptr && surface->component == EditorUiComponentNames::statusFooterDivider) {
				divider = child;
			}
		}
		ASSERT_NE(divider, nullptr);
		EXPECT_FLOAT_EQ(divider->getLayoutState().layoutOffset.y, band.layoutOffset.y);
		EXPECT_FLOAT_EQ(divider->getLayoutState().layoutSize.x, ctx.localSize.x);

		const auto& label = unread->getLayoutState();
		EXPECT_NEAR(label.layoutOffset.y + label.layoutSize.y * 0.5F, band.layoutOffset.y + band.layoutSize.y * 0.5F, 1.F);
	}

	TEST_F(StatusFooter, ShowsRunningProgress) {
		const auto label = named<Text>("footer-progress");
		ASSERT_NE(label, nullptr);
		EXPECT_TRUE(label->getText().empty());
		auto older = make_sptr<NoticeProgress>();
		older->value = 0.25F;
		post(older);
		auto progress = make_sptr<NoticeProgress>();
		progress->value = 0.5F;
		post(progress);
		EXPECT_EQ(center.running().size(), 2u);
		// Several running notices collapse to the newest.
		EXPECT_NE(label->getText().find("Export"), string::npos);
		EXPECT_NE(label->getText().find("50"), string::npos);
		EXPECT_EQ(label->getText().find("25"), string::npos);
	}
}
