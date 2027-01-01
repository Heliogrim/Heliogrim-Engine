#pragma once

#include "InputFloat.hpp"
#include "../../Atom/Atom.hpp"
#include "../../Exp/ActionButton.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	struct InputVecDataAttributes final :
		public engine::reflow::DataAttributes<
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::value, engine::reflow::DataAttribute<math::dvec3>>
		> {
		using DataAttributes::DataAttributes;
	};

	/**
	 * The limits for axis idx_ of a linked vector: limits_, narrowed so that the other axes, scaled by the same factor
	 * from before_, stay inside limits_. Axes which are 0 or already outside do not narrow them.
	 */
	[[nodiscard]] extern math::dvec2 linkedLimits(
		ref<const math::dvec3> before_,
		const u32 idx_,
		const u32 axes_,
		const math::dvec2 limits_
	) noexcept;
}

namespace hg::engine::reflow::uikit {
	/**
	 * Two or three number fields behaving as one input. With two axes z is always 0.
	 */
	class InputVec :
		public InheritMeta<InputVec, engine::reflow::Input<math::dvec3>>,
		public engine::reflow::uikit::Atom<InputVecDataAttributes, void, void> {
	private:
		friend SharedPtr<InputVec> makeInputVec(const u32, const StringView, SharedPtr<Widget>, const StringView);

	public:
		using this_type = InputVec;
		using value_type = math::dvec3;

	public:
		InputVec(
			mref<SharedPtr<Widget>> content_,
			Vector<SharedPtr<engine::reflow::uikit::InputFloat>> inputs_,
			mref<SharedPtr<engine::reflow::uikit::ActionButton>> link_,
			const StringView letters_
		);

		~InputVec() override;

	private:
		Vector<SharedPtr<engine::reflow::uikit::InputFloat>> _inputs;
		SharedPtr<engine::reflow::uikit::ActionButton> _link;
		// One per axis, shown on the tabs and in front of the messages
		String _letters;

		Array<String, 3> _axisMessages;
		math::dvec2 _limits;
		// The vector from before a linked edit, while it runs
		Opt<value_type> _before;
		bool _linked = false;
		// The axis events are ignored (reset) or ignore the link (resetAxis)
		bool _silent = false;
		bool _isolated = false;
		// Whether the link acts, decided between edits
		bool _linkActs = false;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

	public:
		[[nodiscard]] SharedPtr<engine::reflow::uikit::InputFloat> axis(const u32 idx_) const noexcept;

		[[nodiscard]] u32 axisCount() const noexcept;

		[[nodiscard]] StringView letter(const u32 axis_) const;

		// Null without a link icon
		[[nodiscard]] SharedPtr<engine::reflow::uikit::ActionButton> linkButton() const noexcept;

		[[nodiscard]] value_type value() const noexcept override;

		void setValue(ref<const value_type> next_);

		void setDefaultValue(Opt<value_type> default_) override;

		void setMixed(const u32 idx_, const bool mixed_);

		// One axis to its default with one commit, ignoring the link; no commit if it is there already
		void resetAxis(const u32 idx_);

		void setLinked(const bool linked_);

		[[nodiscard]] bool isLinked() const noexcept;

		void setLimits(const f64 min_, const f64 max_);

		void setStep(const f64 step_);

		[[nodiscard]] bool isMixed() const noexcept override;

		[[nodiscard]] bool isChanged() const noexcept override;

		[[nodiscard]] bool isEditing() const noexcept override;

		bool highlightValue(const StringView part_) override;

		[[nodiscard]] bool defersBinding(const StringView slot_) const noexcept override;

	public:
		void onBindingMissing(const StringView slot_, const bool missing_) override;

		void enable() override;

		void disable() override;

		void setReadOnly(const bool readOnly_) override;

	public:
		void reset() override;

		[[nodiscard]] listen_handle_type onInputChange(listen_fn_type<engine::reflow::InputChangeEvent> listenFn_);

	private:
		void onAxisInput(const u32 idx_, const engine::reflow::InputChangePhase phase_);

		// The other axes follow the factor of axis idx_
		void scaleOthers(const u32 idx_, ref<const value_type> before_, ref<value_type> next_);

		void writeSlot(ref<const value_type> next_);

		// Gives every axis its limits and the link button its state
		void updateLink();

		[[nodiscard]] bool isScrubbing() const noexcept;
	};

	/**/

	[[nodiscard]] extern SharedPtr<InputVec> makeInputVec(
		const u32 axes_,
		const StringView unit_ = {},
		SharedPtr<Widget> link_ = nullptr,
		const StringView letters_ = "XYZ"
	);
}
