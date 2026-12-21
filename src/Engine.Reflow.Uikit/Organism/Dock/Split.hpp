#pragma once

#include <Engine.Reflow.Uikit/Atom/Atom.hpp>

#include "SplitAxis.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Lays out panels along one axis by fraction, with draggable handles in between.
	 */
	class Split :
		public InheritMeta<Split, Widget>,
		public Atom<void, BoxLayoutAttributes, void> {
	public:
		using this_type = Split;

		/** Fallback gap when the theme gives the handle no box. */
		inline constexpr static float splitHandleSize = 4.F;
		inline constexpr static float minPanelExtent = 64.F;

	public:
		explicit Split(const SplitAxis axis_);

		~Split() override;

	public:
		/**
		 * Fires when a handle drag ends.
		 */
		std::function<void(std::span<const float>)> onResized;

	private:
		SplitAxis _axis;

		Vector<sptr<Widget>> _panels;
		Vector<float> _fractions;
		/**
		 * Interleaved panels and handles; rebuilt on every structural change.
		 */
		Children _children;

		/* Drag state of the active handle */
		s32 _dragIndex = -1L;
		float _dragStart = 0.F;
		Vector<float> _dragFractions;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		void addChild(sptr<Widget> child_, const float fraction_);

		void removeChild(nmpt<Widget> child_);

		void setFractions(std::span<const float> fractions_);

		[[nodiscard]] SplitAxis axis() const noexcept;

		[[nodiscard]] std::span<const float> fractions() const;

	public:
		[[nodiscard]] const ptr<const Children> children() const override;

		void render(const ptr<ReflowCommandBuffer> cmd_) override;

	public:
		PrefetchSizing prefetchSizing(const ReflowAxis axis_, ref<const ReflowState> state_) const override;

		PassPrefetchSizing passPrefetchSizing(const ReflowAxis axis_, ref<const ReflowPassState> passState_) const override;

		math::fvec2 computeReferenceSize(const ReflowAxis axis_) const override;

		void computeSizing(const ReflowAxis axis_, ref<const ReflowPassState> passState_) override;

		void applyLayout(ref<ReflowState> state_) override;

		[[nodiscard]] math::fvec2 getShrinkFactor() const noexcept override;

		[[nodiscard]] math::fvec2 getGrowFactor() const noexcept override;

	private:
		void rebuild();

		void beginDrag(const u32 handle_, const float pointer_);

		void dragTo(const float pointer_);

		void endDrag();

		[[nodiscard]] float mainLength() const noexcept;

		/**
		 * The gap between panels: the theme's handle box, or splitHandleSize without one.
		 */
		[[nodiscard]] float handleExtent() const noexcept;

		[[nodiscard]] Vector<float> extents(const float total_, std::span<const float> fractions_) const;
	};
}
