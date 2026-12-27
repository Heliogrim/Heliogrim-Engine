#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Atom/Image.hpp>
#include <Engine.Reflow.Uikit/Atom/Text.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/HorizontalLayout.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>
#include <Engine.Reflow.Uikit/Molecule/Input/CodeLink.hpp>

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;
using namespace ReflowModule;

namespace hg::test {
	/* Headless there is no font, so the stand-in gives a text its measure and keeps the layout the link set. */
	class MeasuredText final :
		public uikit::Text {
	private:
		float _min;
		float _preferred;

	public:
		MeasuredText(ref<const uikit::Text> source_, const float min_, const float preferred_) :
			_min(min_),
			_preferred(preferred_) {
			getLayoutAttributes() = source_.getLayoutAttributes();
		}

		PrefetchSizing prefetchSizing(ReflowAxis, ref<const ReflowState>) const override {
			return PrefetchSizing { math::fvec2 { _min, 14.F }, math::fvec2 { _preferred, 14.F } };
		}
	};

	constexpr auto lit = engine::color { 0.9F, 0.8F, 0.7F, 1.F };
	constexpr auto dim = engine::color { 0.1F, 0.2F, 0.3F, 1.F };

	class CodeLink :
		public RouterFixture {
	protected:
		u32 opens = 0u;

		[[nodiscard]] sptr<uikit::CodeLink> makeLink() {
			return makeCodeLink(
				CodeLinkOptions { .file = "Actor.cpp", .line = 42u, .onOpen = [this] { ++opens; } }
			);
		}

		[[nodiscard]] static sptr<uikit::HorizontalLayout> rowOf(ref<const sptr<uikit::CodeLink>> link_) {
			for (const auto& child : *link_->children()) {
				if (const auto layout = Cast<uikit::HorizontalLayout>(child)) {
					return layout;
				}
			}
			return nullptr;
		}

		[[nodiscard]] static u32 gapsOf(ref<const sptr<uikit::CodeLink>> link_) {
			u32 gaps = 0u;
			for (const auto& part : *rowOf(link_)->children()) {
				const auto spacer = Cast<uikit::Surface>(part);
				if (spacer != nullptr && spacer->component == UikitComponentNames::fieldGap) {
					++gaps;
				}
			}
			return gaps;
		}

		[[nodiscard]] static Vector<sptr<uikit::Text>> textsOf(ref<const sptr<uikit::CodeLink>> link_) {
			Vector<sptr<uikit::Text>> texts;
			for (const auto& part : *rowOf(link_)->children()) {
				if (const auto text = Cast<uikit::Text>(part)) {
					texts.emplace_back(text);
				}
			}
			return texts;
		}

		/* Every part has a base look and a disabled one */
		[[nodiscard]] static sptr<uikit::ThemeProvider> themed(ref<const sptr<uikit::CodeLink>> link_) {
			auto theme = theming::Theme {};
			for (const auto component : { UikitComponentNames::fieldText, UikitComponentNames::codeLinkLine,
				UikitComponentNames::codeLinkIcon }) {

				auto off = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eDisable } };
				off.text.with<attr::TextStyle::color>(dim);
				off.paint.with<attr::PaintStyle::tint>(dim);

				auto style = theming::ComponentStyle {};
				style.text.with<attr::TextStyle::color>(lit);
				style.paint.with<attr::PaintStyle::tint>(lit);
				style.states.emplace_back(::hg::move(off));
				theme.addComponentStyle(component, ::hg::move(style));
			}

			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(::hg::move(theme));

			auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(link_);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);
			return provider;
		}

		[[nodiscard]] static sptr<uikit::Surface> makeSurfaceIcon() {
			auto icon = make_sptr<uikit::Surface>();
			icon->component = String { UikitComponentNames::codeLinkIcon };
			return icon;
		}
	};

	TEST_F(CodeLink, ClickOpensOnce) {

		const auto link = makeLink();
		size(link, 100.F);
		mount(link);

		/* A release that was pressed elsewhere does not open */

		mouse(200.F, 5.F, true, 1u);
		mouse(5.F, 5.F, false, 1u);
		EXPECT_EQ(opens, 0u);

		/**/

		mouse(5.F, 5.F, true, 1u);
		mouse(5.F, 5.F, false, 1u);
		EXPECT_EQ(opens, 1u);
	}

	TEST_F(CodeLink, EnterAndSpaceOpen) {

		const auto link = makeLink();
		size(link, 100.F);
		mount(link);

		link->invokeOnKeyDown(KeyboardEvent { ::hg::engine::input::key::enter, true, 0u });
		link->invokeOnKeyDown(KeyboardEvent { ::hg::engine::input::key::space, true, 0u });

		EXPECT_TRUE(link->isFocusable());
		EXPECT_EQ(opens, 2u);
	}

	TEST_F(CodeLink, WithoutCallbackClickAndEnterDoNothing) {
		const auto link = makeCodeLink(CodeLinkOptions { .file = "Actor.cpp", .line = 42u });
		size(link, 100.F);
		mount(link);

		mouse(5, 5, true, 1u);
		const auto released = mouse(5, 5, false, 1u);
		link->invokeOnKeyDown(KeyboardEvent { ::hg::engine::input::key::enter, true, 0u });

		EXPECT_TRUE(released.isConsumed());
	}

	TEST_F(CodeLink, DisabledDoesNotOpen) {

		const auto link = makeLink();
		link->setEnabled(false);
		size(link, 100.F);
		mount(link);

		mouse(5.F, 5.F, true, 1u);
		mouse(5.F, 5.F, false, 1u);
		link->invokeOnKeyDown(KeyboardEvent { ::hg::engine::input::key::enter, true, 0u });
		link->invokeOnKeyDown(KeyboardEvent { ::hg::engine::input::key::space, true, 0u });

		EXPECT_FALSE(link->isFocusable());
		EXPECT_EQ(opens, 0u);
	}

	TEST_F(CodeLink, LongNameKeepsLineNumber) {

		const auto link = makeLink();
		size(link, 100.F);

		const auto row = rowOf(link);
		ASSERT_NE(row, nullptr);

		sptr<Widget> file;
		sptr<Widget> line;
		const Vector<sptr<Widget>> parts = *row->children();
		row->clearChildren();
		for (const auto& part : parts) {
			const auto text = Cast<uikit::Text>(part);
			if (text == nullptr) {
				row->addChild(part);

			} else if (file == nullptr) {
				file = make_sptr<MeasuredText>(*text, 0.F, 400.F);
				row->addChild(file);

			} else {
				EXPECT_EQ(text->getText(), ": 42");
				line = make_sptr<MeasuredText>(*text, 0.F, 30.F);
				row->addChild(line);
			}
		}
		ASSERT_NE(line, nullptr);

		mount(link);
		tick(window);

		const auto& box = link->getLayoutState();
		const auto& name = file->getLayoutState();
		const auto& number = line->getLayoutState();
		EXPECT_LT(name.layoutSize.x, 400.F);
		EXPECT_GT(name.layoutSize.x, 0.F);
		EXPECT_FLOAT_EQ(number.layoutSize.x, 30.F);
		EXPECT_LE(name.layoutOffset.x + name.layoutSize.x, number.layoutOffset.x);
		EXPECT_LE(number.layoutOffset.x + number.layoutSize.x, box.layoutOffset.x + box.layoutSize.x);
	}

	TEST_F(CodeLink, LineZeroShowsNoNumber) {

		const auto link = makeCodeLink(CodeLinkOptions { .file = "Actor.cpp" });

		const auto texts = textsOf(link);

		ASSERT_EQ(texts.size(), 1u);
		EXPECT_EQ(texts.front()->getText(), "Actor.cpp");
		EXPECT_EQ(gapsOf(link), 0u);
	}

	TEST_F(CodeLink, IconsGetAGapOnlyWhenGiven) {

		const auto leading = makeSurfaceIcon();
		const auto trailing = makeSurfaceIcon();

		const auto bare = makeLink();
		const auto full = makeCodeLink(
			CodeLinkOptions { .file = "Actor.cpp", .line = 42u, .leading = leading, .trailing = trailing }
		);

		/* One gap before the number, one more per icon */

		EXPECT_EQ(gapsOf(bare), 1u);
		EXPECT_EQ(gapsOf(full), 3u);
	}

	TEST_F(CodeLink, DisabledDimsTexts) {

		const auto link = makeLink();
		const auto provider = themed(link);
		const auto texts = textsOf(link);
		ASSERT_EQ(texts.size(), 2u);

		link->setEnabled(false);

		for (const auto& text : texts) {
			EXPECT_EQ(text->get<attr::TextStyle::color>(), dim);
		}
	}

	TEST_F(CodeLink, SurfaceIconFollowsDisabled) {

		const auto icon = makeSurfaceIcon();
		const auto link = makeCodeLink(CodeLinkOptions { .file = "Actor.cpp", .leading = icon });
		const auto provider = themed(link);
		ASSERT_EQ(icon->get<attr::PaintStyle::tint>(), lit);

		link->setEnabled(false);
		EXPECT_EQ(icon->get<attr::PaintStyle::tint>(), dim);

		link->setEnabled(true);
		EXPECT_EQ(icon->get<attr::PaintStyle::tint>(), lit);
	}

	TEST_F(CodeLink, IconOutlivingItsLinkHasNoHost) {

		const auto surface = makeSurfaceIcon();
		const auto image = make_sptr<uikit::Image>();
		auto link = makeCodeLink(CodeLinkOptions { .file = "Actor.cpp", .leading = surface, .trailing = image });
		ASSERT_TRUE(static_cast<bool>(surface->stateHost));
		ASSERT_FALSE(image->stateHost.expired());

		link.reset();

		EXPECT_FALSE(static_cast<bool>(surface->stateHost));
		EXPECT_TRUE(image->stateHost.expired());
	}

	TEST_F(CodeLink, DisablingBetweenPressAndReleaseDoesNotOpen) {

		const auto link = makeLink();
		size(link, 100.F);
		mount(link);

		mouse(5, 5, true, 1u);
		link->setEnabled(false);
		mouse(5, 5, false, 1u);

		EXPECT_EQ(opens, 0u);
	}

	TEST_F(CodeLink, OtherButtonsDoNotOpen) {

		const auto link = makeLink();
		size(link, 100.F);
		mount(link);

		// The router names only the left button; 2 and 3 are middle and right
		for (const u32 button : { 2u, 3u }) {
			mouse(5, 5, true, button);
			mouse(5, 5, false, button);
		}

		EXPECT_EQ(opens, 0u);
	}
}
