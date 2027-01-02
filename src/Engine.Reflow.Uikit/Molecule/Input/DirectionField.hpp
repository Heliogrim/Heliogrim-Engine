#pragma once

#include "DirectionGlobe.hpp"
#include "SliderFieldInput.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	struct DirectionFieldDataAttributes final :
		public engine::reflow::DataAttributes<
			engine::reflow::NamedAttribute<
				engine::reflow::attr::InputData::value,
				engine::reflow::DataAttribute<math::dvec2>
			>
		> {
		using DataAttributes::DataAttributes;
	};
}

namespace hg::engine::reflow::uikit {
	/**
	 * A direction as a globe with a number for azimuth and one for elevation, in degrees.
	 */
	class DirectionField :
		public InheritMeta<
			DirectionField,
			SliderFieldInput<math::dvec2, DirectionFieldDataAttributes, engine::reflow::uikit::DirectionGlobe, 2u>
		> {
	private:
		friend SharedPtr<DirectionField> makeDirectionField();

	public:
		using this_type = DirectionField;
		using value_type = math::dvec2;

	public:
		DirectionField(
			mref<SharedPtr<Widget>> content_,
			mref<SharedPtr<DirectionGlobe>> globe_,
			mref<numbers_type> numbers_
		);

		~DirectionField() override;

	private:
		// The mixed flags at the first live step, which a cancel brings back
		Opt<std::array<bool, 2u>> _gestureMixed = None;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		void tick() override;

	public:
		// The only change of the value from outside, it emits nothing
		void setValue(const math::dvec2 next_);

		void setDefaultValue(Opt<math::dvec2> default_) override;

		// 0 is the azimuth, 1 the elevation
		void setMixed(const u32 axis_, const bool mixed_);

		void reset() override;

	public:
		[[nodiscard]] SharedPtr<DirectionGlobe> globe() const noexcept;

		[[nodiscard]] SharedPtr<engine::reflow::uikit::InputFloat> number(const u32 axis_) const noexcept;

		[[nodiscard]] math::dvec2 gestureDelta() const noexcept;

		// A mixed field differs from every default
		[[nodiscard]] bool isChanged() const noexcept override;

	private:
		void onGlobeInput(const engine::reflow::InputChangePhase phase_);

		void onNumberInput(const u32 axis_, const engine::reflow::InputChangePhase phase_);
	};

	/**/

	[[nodiscard]] extern SharedPtr<DirectionField> makeDirectionField();
}
