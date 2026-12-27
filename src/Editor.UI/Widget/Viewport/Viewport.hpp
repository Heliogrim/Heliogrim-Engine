#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

// fwd-decl: Heliogrim stays textual and its Universe.hpp breaks the Editor.UI GMF
namespace hg {
	class CameraActor;
	class Universe;
}

namespace hg::engine::core {
	class Universe;
}

namespace hg::engine::graphics {
	class Swapchain;
	class VkSwapchain;
	class RenderTarget;
}

namespace hg::engine::reflow {
	class Viewport :
		public Widget,
		public uikit::Atom<void, BoxLayoutAttributes, void> {
	public:
		using this_type = Viewport;

	public:
		Viewport();

		~Viewport() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		bool shouldTick() const noexcept override;

		void tick() override;

	private:
		void tidy();

	private:
		smr<graphics::VkSwapchain> _swapChain;
		nmpt<graphics::RenderTarget> _renderTarget;

		smr<graphics::Texture> _currentSwapChainImage;
		::hg::_::VkSemaphore _currentImageSignal;
		Vector<::hg::_::VkSemaphore> _currentImageWaits;

	protected:
		StringView _renderer;
		// Archetype actor: relocates on mount, so it is held by ref and resolved on use.
		ActorRef<CameraActor> _cameraActor;
		SharedPtr<::hg::engine::core::Universe> _cameraUniverse;

		struct CameraControls {
			bool forward : 1 = false;
			bool left : 1 = false;
			bool backward : 1 = false;
			bool right : 1 = false;
			bool up : 1 = false;
			bool down : 1 = false;
			bool boost : 1 = false;
		} _cameraControls;

	public:
		[[nodiscard]] smr<graphics::Swapchain> getSwapchain() const noexcept;

		[[nodiscard]] bool hasMountedRenderTarget() const noexcept;

		[[nodiscard]] const non_owning_rptr<CameraActor> getCameraActor() const noexcept;

		void setViewportTarget(StringView renderer_, Universe universe_, const ActorRef<CameraActor> camera_);

		void updateCameraWithCtrl();

	private:
		std::array<math::vec2, 4> _uvs;

		math::uivec2 _viewSize;
		Vector<std::function<void(mref<smr<graphics::VkSwapchain>>, mref<smr<graphics::VkSwapchain>>)>> _viewListen;

		// The camera takes it in tick, rebuildView runs where the Registry must not be written.
		float _aspectRatio;
		bool _aspectPending;

	private:
		[[nodiscard]] math::uivec2 actualViewExtent() const noexcept;

		[[nodiscard]] bool viewHasChanged() const noexcept;

		void handleViewListener(cref<smr<graphics::VkSwapchain>> prev_, cref<smr<graphics::VkSwapchain>> next_);

		[[nodiscard]] smr<graphics::VkSwapchain> buildNextView(cref<math::uivec2> extent_) const;

		void remountRenderTarget();

	public:
		void rebuildView();

		void resizeView(cref<math::uivec2> extent_);

		void addResizeListener(
			mref<std::function<void(mref<smr<graphics::VkSwapchain>>, mref<smr<graphics::VkSwapchain>>)>> fnc_
		);

		void removeResizeListener();

	public:
		const ptr<const NullChildren> children() const override;

	public:
		void render(const ptr<ReflowCommandBuffer> cmd_) override;

	public:
		PrefetchSizing prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const override;

		PassPrefetchSizing passPrefetchSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) const override;

		math::fvec2 computeReferenceSize(ReflowAxis axis_) const override;

		void computeSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) override;

		void applyLayout(ref<ReflowState> state_) override;

		[[nodiscard]] math::fvec2 getShrinkFactor() const noexcept override;

		[[nodiscard]] math::fvec2 getGrowFactor() const noexcept override;

	public:
		[[nodiscard]] bool isFocusable() const noexcept override;

		EventReply invokeOnFocus(cref<FocusEvent> event_) override;

		EventReply invokeOnBlur(cref<FocusEvent> event_) override;

		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

		EventReply invokeOnKeyUp(ref<const KeyboardEvent> event_) override;

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseEnter(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnMouseMove(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnMouseLeave(ref<const MouseMoveEvent> event_) override;
	};
}
