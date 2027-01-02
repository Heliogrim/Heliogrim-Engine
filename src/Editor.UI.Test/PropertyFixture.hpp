#pragma once

#include <gtest/gtest.h>

/**/

#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "FieldHost.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI;
import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import std;
#endif

namespace hg::test {
	class PropertyTarget : public ::testing::Test {
	protected:
		inline static uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;

		static void SetUpTestSuite() {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
		}

		static void TearDownTestSuite() {
			_engine.reset();
		}
	};

	class LightFields :
		public PropertyTarget {
	public:
		/* The handle has no extent without a theme */
		static void showThemed(FieldHost& host_, ref<const sptr<engine::reflow::Widget>> view_) {
			auto themes = Vector<engine::reflow::theming::Theme> {};
			themes.emplace_back(hg::editor::ui::makeEditorTheme({}));
			host_.window->setProviderThemes(::hg::move(themes));
			host_.show(view_);
			host_.reflow();
		}

		static void button(ref<const FieldHost> host_, const math::ivec2 at_, const bool down_) {
			engine::reflow::WindowManager::get()->route(
				host_.window,
				engine::input::event::MouseButtonEvent { at_, 1u, down_, 0u }
			);
		}
	};
}
