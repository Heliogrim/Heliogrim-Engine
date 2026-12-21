#pragma once

#include "Atom.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Graphics;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	class Image :
		public InheritMeta<Image, LeafWidget>,
		public Atom<
			ImageDataAttributes,
			BoxLayoutAttributes,
			ImageStyleAttributes
		> {
	public:
		using this_type = Image;

	public:
		Image();

		Image(mref<ReflowClassList> classList_, mref<SharedPtr<Widget>> parent_);

		~Image() override;

	public:
		/**
		 * When set, the image style resolves with this widget's states merged in. The host calls onStyleStatesChanged itself.
		 */
		wptr<const Widget> stateHost {};

	public:
		[[nodiscard]] string getTag() const noexcept override;

	private:
		std::array<math::vec2, 4> _uvs;

		/** Owns the texture so the view outlives every render; render() reads the published value. */
		smr<graphics::TextureResource> _resource;

	public:
		void setResource(mref<smr<graphics::TextureResource>> resource_) noexcept {
			_resource = ::hg::move(resource_);
		}

	public:
		void render(const ptr<ReflowCommandBuffer> cmd_) override;

	public:
		void onStyleStatesChanged() override;

		void cascadeContextChange(bool invalidate_) override;

		PrefetchSizing prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const override;

		PassPrefetchSizing passPrefetchSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) const override;

		math::fvec2 getShrinkFactor() const noexcept override;

		math::fvec2 getGrowFactor() const noexcept override;

	private:
		void resolveImageStyle();
	};
}
