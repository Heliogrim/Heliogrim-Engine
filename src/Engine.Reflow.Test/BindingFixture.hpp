#pragma once

#include <gtest/gtest.h>

/**/

#include "TreeFixture.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::test {
	using ReflowModule::TreeFixture;

	class Binding :
		public TreeFixture {
	public:
		engine::reflow::BindingScheduler scheduler;
		sptr<engine::reflow::Window> window = make_sptr<engine::reflow::Window>();
		sptr<engine::reflow::uikit::VerticalLayout> panel = make_sptr<engine::reflow::uikit::VerticalLayout>();
		std::chrono::steady_clock::time_point now {};

	public:
		void SetUp() override {
			window->setBindingScheduler(&scheduler);
			window->setContent(panel);
		}

		u32 run(const std::chrono::milliseconds step_ = std::chrono::milliseconds { 16 }) {
			now += step_;
			return scheduler.tick(now);
		}

		[[nodiscard]] sptr<engine::reflow::uikit::Text> mounted() const {
			auto text = make_sptr<engine::reflow::uikit::Text>();
			panel->addChild(text);
			return text;
		}

		[[nodiscard]] static engine::reflow::Source<String> counted(ref<u32> reads_) {
			return engine::reflow::poll<String>(
				[&reads_] {
					++reads_;
					return String { "value" };
				}
			);
		}

		static void bindText(ref<engine::reflow::uikit::Text> text_, engine::reflow::Source<String> source_) {
			engine::reflow::bindSlot<engine::reflow::attr::TextData::text>(text_, std::move(source_));
		}
	};
}
