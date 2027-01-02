#pragma once

#include "CascadeLabels.hpp"
#include "CascadeSplitValue.hpp"
#include "Slider.hpp"
#include "../../Exp/ActionButton.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	struct CascadeSplitDataAttributes final :
		public engine::reflow::DataAttributes<
			engine::reflow::NamedAttribute<
				engine::reflow::attr::InputData::value,
				engine::reflow::DataAttribute<CascadeSplitValue>
			>
		> {
		using DataAttributes::DataAttributes;
	};
}

namespace hg::engine::reflow::uikit {
	/**
	 * The borders of shadow cascades on a bar in metres from near to far, and below it a slider for their spacing.
	 * A moved border keeps lambda, a move of the blend writes all borders. It has no limits, so no span either.
	 */
	class CascadeSplit :
		public InheritMeta<CascadeSplit, SliderInput<CascadeSplitValue, CascadeSplitDataAttributes>> {
	private:
		friend SharedPtr<CascadeSplit> makeCascadeSplit(const ::hg::f32, const ::hg::f32, const ::hg::u32);

	public:
		using this_type = CascadeSplit;

	public:
		CascadeSplit(
			mref<SharedPtr<engine::reflow::uikit::SliderTrack>> track_,
			mref<SharedPtr<Slider>> blend_,
			const ::hg::f32 near_,
			const ::hg::f32 far_,
			const ::hg::u32 count_
		);

		~CascadeSplit() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	private:
		SharedPtr<Slider> _blend;
		SharedPtr<CascadeLabels> _labels;
		// "Linear" and "Log" at the ends of the blend
		std::array<SharedPtr<ActionButton>, 2> _words;
		::hg::f32 _near;
		::hg::f32 _far;
		::hg::u32 _count;

	public:
		[[nodiscard]] SharedPtr<Slider> blend() const noexcept { return _blend; }

		[[nodiscard]] value_type value() const noexcept override;

		/** "Linear", or "Log". A click spaces the borders for that end of the blend. */
		[[nodiscard]] SharedPtr<ActionButton> word(const bool log_) const noexcept { return _words[log_]; }

		/** 0 is near, the count of cascades is far. */
		[[nodiscard]] SharedPtr<Text> label(const ::hg::u32 index_) const;

		void setSpan(ref<const math::dvec2>) = delete;

		/** A new range or count cancels an open gesture and writes the borders of the formula, without an event. */
		void setRange(const ::hg::f32 near_, const ::hg::f32 far_);

		/** 2 to 4 cascades, else as setRange(). */
		void setCount(const ::hg::u32 count_);

		/** As SliderInput::setValue(), also for a drag of the blend. */
		void setValue(const value_type next_);

		void setDefaultValue(Opt<value_type> default_) override;

		/** Of the borders and the blend together. */
		void setMixed(const bool mixed_);

		[[nodiscard]] bool isEditing() const noexcept override;

		void reset() override;

	public:
		void enable() override;

		void disable() override;

		void setReadOnly(const bool readOnly_) override;

		void onBindingMissing(const StringView slot_, const bool missing_) override;

		void settleEdit() override;

	private:
		// The distance kept between two borders, and to near and far
		[[nodiscard]] ::hg::f64 distance() const noexcept;

		[[nodiscard]] math::dvec2 range() const noexcept;

		// Where a border may go in a gesture which started at base_
		[[nodiscard]] math::dvec2 bounds(const ::hg::u32 border_, ref<const value_type> base_) const noexcept;

		[[nodiscard]] ::hg::f32 constrained(
			const ::hg::f64 requested_,
			const ::hg::u32 border_,
			ref<const value_type> base_
		) const noexcept;

		[[nodiscard]] value_type taken(value_type value_) const noexcept;

		void moved(const ::hg::u32 border_, const ::hg::f64 position_, const engine::reflow::InputChangePhase phase_);

		void blended(const engine::reflow::InputChangePhase phase_);

		// One gesture with a single eCommit
		void commitKey(const ::hg::u32 border_, const ::hg::f64 requested_);

		// One eCommit, none if the split already is there
		void spaceToEnd(const bool log_);

		void respace(const ::hg::f32 near_, const ::hg::f32 far_, const ::hg::u32 count_);

		void write(const value_type next_) override;

		void showValue() override;

		void showFills();

		void showLabels();

		// The words are locked as long as the split is
		void lockWords();
	};

	/** 2 to 4 cascades between near_ and far_, with 0 < near_ < far_. */
	[[nodiscard]] extern SharedPtr<CascadeSplit> makeCascadeSplit(
		const ::hg::f32 near_,
		const ::hg::f32 far_,
		const ::hg::u32 count_
	);
}
