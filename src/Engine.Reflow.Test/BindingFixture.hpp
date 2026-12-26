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
	using namespace engine::reflow;
	using namespace std::chrono_literals;
	using ReflowModule::TreeFixture;

	class Binding :
		public TreeFixture {
	public:
		BindingScheduler scheduler;
		sptr<Window> window = make_sptr<Window>();
		sptr<uikit::VerticalLayout> panel = make_sptr<uikit::VerticalLayout>();
		std::chrono::steady_clock::time_point now {};

	public:
		void SetUp() override {
			window->setBindingScheduler(&scheduler);
			window->setContent(panel);
		}

		u32 run(const std::chrono::milliseconds step_ = 16ms) {
			now += step_;
			return scheduler.tick(now);
		}

		[[nodiscard]] sptr<uikit::Text> mounted() const {
			auto text = make_sptr<uikit::Text>();
			panel->addChild(text);
			return text;
		}

		[[nodiscard]] static Source<String> counted(ref<u32> reads_) {
			return poll<String>(
				[&reads_] {
					++reads_;
					return String { "value" };
				}
			);
		}

		static void bindText(ref<uikit::Text> text_, Source<String> source_) {
			bindSlot<attr::TextData::text>(text_, std::move(source_));
		}
	};
}
