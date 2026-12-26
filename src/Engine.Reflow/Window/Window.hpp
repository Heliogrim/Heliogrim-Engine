#pragma once

#include "Layer.hpp"
#include "WindowType.hpp"
#include "../Children.hpp"
#include "../FocusPath.hpp"
#include "../Widget/__fwd.hpp"
#include "../Widget/Widget.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Platform;
#endif

namespace hg::engine::reflow {
	class EventRouter;
}

namespace hg::engine::reflow {
	class Window :
		public InheritMeta<Window, Widget>,
		public theming::ThemeProvisioner {
	public:
		friend class ::hg::engine::reflow::EventRouter;

	public:
		using this_type = Window;

	public:
		Window();

		~Window() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	private:
		void tidy();

	private:
		ptr<platform::NativeWindow> _nativeWindow;

	public:
		[[nodiscard]] nmpt<platform::NativeWindow> nativeWindow() const noexcept;

		// Set by the WindowManager that owns the native window.
		void setNativeWindow(const ptr<platform::NativeWindow> nativeWindow_) noexcept;

	private:
		WindowType _type;

		math::vec2 _screenPos;
		math::vec2 _clientSize;

		bool _resizable;
		bool _closeable;

		string _title;

	public:
		void setClientSize(cref<math::vec2> nextClientSize_);

		math::vec2 getClientSize() const noexcept;

		/**
		 * Theming
		 */

	private:
		Vector<theming::Theme> _providerThemes;

	public:
		[[nodiscard]] std::span<const theming::Theme> getProviderThemes() const noexcept;

		void setProviderThemes(mref<Vector<theming::Theme>> themes_);

		[[nodiscard]] Opt<ref<const ThemeProvisioner>> findParentProvisioner() const noexcept override;

		[[nodiscard]] Opt<ref<const ThemeProvisioner>> cachedUpdateNearestProvisioner(bool localInvalidate_) noexcept override;

		/**
		 * Child- & Layer-Handling
		 */

	private:
		FixedChildren<2> _children;

	public:
		void setTitleBar(sptr<Widget> titleBar_);

		void setContent(sptr<Widget> content_);

	public:
		[[nodiscard]] sptr<Widget> root() const override;

		[[nodiscard]] const ptr<const Children> children() const override;

	private:
		Vector<uptr<Layer>> _layers;

	public:
		[[nodiscard]] nmpt<Layer> requestLayer(const LayerBand band_, cref<sptr<Host>> host_);

		[[nodiscard]] std::span<const uptr<Layer>> layers() const noexcept;

		void dropLayer(nmpt<Host> host_);

		void dropLayer(nmpt<Layer> layer_);

		/**
		 * Focus Path
		 */

	private:
		FocusPath _focus;

	public:
		[[nodiscard]] cref<FocusPath> getFocusPath() const noexcept;

		[[nodiscard]] sptr<Widget> getFocusTarget() const noexcept;

		/**
		 * Data Watcher
		 */

	public:
		void setDataWatcher(mref<Opt<ref<DataWatcher>>> watcher_);

		/**
		 * Data Bindings
		 */
	public:
		void setBindingScheduler(const ptr<BindingScheduler> scheduler_);

		/**
		 * Rendering
		 */

	public:
		void render(const ptr<ReflowCommandBuffer> cmd_) override;

		/**
		 * Sizing & Layout
		 */

	public:
		PrefetchSizing prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const override;

		PassPrefetchSizing passPrefetchSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) const override;

		math::fvec2 computeReferenceSize(ReflowAxis axis_) const override;

		void computeSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) override;

		void applyLayout(ref<ReflowState> state_) override;

		[[nodiscard]] math::fvec2 getShrinkFactor() const noexcept override;

		[[nodiscard]] math::fvec2 getGrowFactor() const noexcept override;
	};
}
