#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	TEST(Source, PollReturnsValueReferenceAndNone) {
		const auto stored = 2;
		auto byValue = poll([] { return 1; });
		auto byReference = poll([&stored]() -> ref<const int> { return stored; });
		auto byNone = poll([] { return Opt<int> { None }; });

		auto into = 0;
		EXPECT_TRUE(byValue.read(into));
		EXPECT_EQ(into, 1);
		EXPECT_TRUE(byReference.read(into));
		EXPECT_EQ(into, 2);
		EXPECT_FALSE(byNone.read(into));
		EXPECT_EQ(into, 2);
	}

	TEST(Source, PollKeepsRateOrTakesFallback) {
		const auto fn = [] { return 1; };

		EXPECT_EQ(poll(fn, PollRate::eHz1).rate(PollRate::eHz4), PollRate::eHz1);
		EXPECT_EQ(poll(fn).rate(PollRate::eHz4), PollRate::eHz4);
	}

	TEST(Source, SignalSetIsEqualityGated) {
		auto signal = Signal<int> {};

		EXPECT_TRUE(signal.set(1));
		EXPECT_FALSE(signal.set(1));
		EXPECT_EQ(signal.value(), 1);
	}

	TEST(Source, SignalSourceIsNotPolled) {
		const auto signal = Signal<int> {};

		EXPECT_FALSE(signal.source().rate(PollRate::eHz30).has_value());
	}

	TEST(Source, SourceOutlivesSignal) {
		auto signal = std::make_unique<Signal<int>>(3);
		auto source = signal->source();
		signal->set(4);
		signal.reset();

		auto into = 0;
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(into, 4);
	}

	TEST(Source, SubscribeKeepsOneEntryPerLiveBinding) {
		/* Aliasing pointers own an int, so BindingBase stays incomplete. */
		const auto makeBinding = [] { return sptr<BindingBase> { make_sptr<int>(0), nullptr }; };
		auto bindings = Vector<wptr<BindingBase>> {};
		auto first = makeBinding();
		const auto second = makeBinding();

		subscribeBinding(bindings, first);
		subscribeBinding(bindings, first);
		EXPECT_EQ(bindings.size(), 1);

		subscribeBinding(bindings, second);
		EXPECT_EQ(bindings.size(), 2);

		first.reset();
		subscribeBinding(bindings, second);
		EXPECT_EQ(bindings.size(), 1);
	}

	TEST(Source, MapCallsOnlyOnChange) {
		auto signal = Signal<int> { 2 };
		auto calls = 0;
		auto source = signal.source() | map(
			[&calls](const int value_) {
				++calls;
				return value_ * 10;
			}
		);

		auto into = 0;
		for (auto i = 0; i < 3; ++i) {
			EXPECT_TRUE(source.read(into));
		}
		EXPECT_EQ(calls, 1);
		EXPECT_EQ(into, 20);

		signal.set(3);
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(calls, 2);
		EXPECT_EQ(into, 30);
	}

	TEST(Source, ComputedTakesFastestInputRate) {
		const auto signal = Signal<int> {};
		const auto fn = [] { return 1; };
		const auto sum = [](const int lhs_, const int rhs_) { return lhs_ + rhs_; };

		EXPECT_EQ(computed(sum, poll(fn, PollRate::eHz1), poll(fn, PollRate::eHz30)).rate(PollRate::eHz4), PollRate::eHz30);
		EXPECT_EQ(computed(sum, poll(fn, PollRate::eHz30), poll(fn, PollRate::eHz1)).rate(PollRate::eHz4), PollRate::eHz30);
		EXPECT_EQ((signal.source() | combine(poll(fn, PollRate::eHz4), sum)).rate(PollRate::eFrame), PollRate::eHz4);
		EXPECT_FALSE(computed(sum, signal.source(), signal.source()).rate(PollRate::eFrame).has_value());
	}

	TEST(Source, ComputedHasNoValueWithoutAnInput) {
		auto input = Opt<int> { None };
		auto calls = 0;
		auto source = computed(
			[&calls](const int lhs_, const int rhs_) {
				++calls;
				return lhs_ + rhs_;
			},
			poll([&input] { return input; }),
			poll([] { return 1; })
		);

		auto into = 0;
		EXPECT_FALSE(source.read(into));
		EXPECT_EQ(calls, 0);

		input = SomeVal<int>(2);
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(into, 3);

		input = None;
		EXPECT_FALSE(source.read(into));

		/* The same input again still calls fn_, the gap dropped the result. */
		input = SomeVal<int>(2);
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(calls, 2);
	}

	TEST(Source, FilterKeepsLastPassingValue) {
		auto signal = Signal<int> { 1 };
		auto source = signal.source() | filter([](const int value_) { return value_ % 2 == 0; });

		auto into = 0;
		EXPECT_FALSE(source.read(into));
		signal.set(2);
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(into, 2);
		signal.set(3);
		into = 0;
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(into, 2);
	}

	TEST(Source, DistinctUsesItsComparison) {
		auto signal = Signal<float> { 1.0F };
		auto source = signal.source() | distinct([](const float lhs_, const float rhs_) { return std::abs(lhs_ - rhs_) <= 0.1F; });

		auto into = 0.0F;
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(into, 1.0F);
		signal.set(1.08F);
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(into, 1.0F);
		signal.set(1.16F);
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(into, 1.16F);
	}

	TEST(Source, OperatorsReportAMissingInput) {
		const auto missing = [] {
			return poll([] { return Opt<int> { None }; });
		};
		auto number = 0;
		auto text = String {};

		auto filtered = missing() | filter([](const int) { return true; });
		auto distinctive = missing() | distinct([](const int lhs_, const int rhs_) { return lhs_ == rhs_; });
		auto formatted = missing() | format("{} %");

		EXPECT_FALSE(filtered.read(number));
		EXPECT_FALSE(distinctive.read(number));
		EXPECT_FALSE(formatted.read(text));
	}

	TEST(Source, FormatWritesText) {
		auto source = poll([] { return 42; }) | format("{} %");

		auto into = String {};
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(into, "42 %");
		EXPECT_TRUE(source.read(into));
		EXPECT_EQ(into, "42 %");
	}

	TEST(Source, FormatPanicsOnMalformedString) {
		auto source = poll([] { return 42; }) | format("{");

		auto into = String {};
		EXPECT_DEATH(std::ignore = source.read(into), "invalid format string");
	}
}
