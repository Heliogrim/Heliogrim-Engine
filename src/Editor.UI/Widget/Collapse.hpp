#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	class Collapse :
		public InheritMeta<Collapse, engine::reflow::Widget>,
		public engine::reflow::uikit::Atom<void, engine::reflow::BoxLayoutAttributes, void> {
	public:
		using this_type = Collapse;

	public:
		Collapse();

		Collapse(mref<engine::reflow::ReflowClassList> classList_, mref<SharedPtr<Widget>> parent_);

		~Collapse() override;

	private:
		bool _collapsed;
		engine::reflow::FixedChildren<3uL> _children;

	public:
		/** Runs when the user toggles the fold through its FoldHeader, never for a call. */
		std::function<void(bool collapsed_)> onToggle;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		void collapse();

		void expand();

		[[nodiscard]] bool isCollapsed() const noexcept;

		void setCollapsed(const bool collapsed_);

	public:
		[[nodiscard]] const ptr<const engine::reflow::FixedChildren<3>> children() const noexcept override;

		void setHeader(mref<SharedPtr<Widget>> header_);

		void setContent(mref<SharedPtr<Widget>> content_);

		/** Stays below the content, open or closed. */
		void setFooter(mref<SharedPtr<Widget>> footer_);

	public:
		void render(const ptr<engine::reflow::ReflowCommandBuffer> cmd_) override;

	public:
		engine::reflow::PrefetchSizing prefetchSizing(
			engine::reflow::ReflowAxis axis_,
			ref<const engine::reflow::ReflowState> state_
		) const override;

		engine::reflow::PassPrefetchSizing passPrefetchSizing(
			engine::reflow::ReflowAxis axis_,
			ref<const engine::reflow::ReflowPassState> passState_
		) const override;

		math::fvec2 computeReferenceSize(engine::reflow::ReflowAxis axis_) const override;

		void computeSizing(engine::reflow::ReflowAxis axis_, ref<const engine::reflow::ReflowPassState> passState_) override;

		void applyLayout(ref<engine::reflow::ReflowState> state_) override;

		math::fvec2 getGrowFactor() const noexcept override;

		math::fvec2 getShrinkFactor() const noexcept override;
	};
}
