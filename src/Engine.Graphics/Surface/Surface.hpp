#pragma once

#include <Engine.Common/Sal.hpp>

#include "../API/__vkFwd.hpp"
#include "../Application/Application.hpp"
#include "../Device/Device.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.Types;
#endif

namespace hg::engine::platform {
	class NativeWindow;
}

namespace hg::engine::graphics {
	class Swapchain;
}

namespace hg::engine::graphics {
	class Surface {
	public:
		using value_type = Surface;
		using reference_type = value_type&;
		using const_reference_type = const value_type&;

		Surface() noexcept;

		Surface(mref<uptr<platform::NativeWindow>> window_, _In_ ref<Application> application_);

		~Surface();

		void setup();

		void destroy();

		[[nodiscard]] TextureFormat getImageFormat(const Device& device_) const;

		[[nodiscard]] nmpt<Application> getApplication() const noexcept;

		[[nodiscard]] nmpt<platform::NativeWindow> getNativeWindow() const noexcept;

		[[nodiscard]] vk::SurfaceKHR getVkSurfaceKhr() const noexcept;

		operator vk::SurfaceKHR() const;

	private:
		uptr<platform::NativeWindow> _window;
		nmpt<Application> _application;

		VkSurfaceKHR _surface = nullptr;

		vk::SurfaceKHR createApiSurface();

	private:
		smr<Swapchain> _swapchain;

	public:
		[[nodiscard]] cref<smr<Swapchain>> swapchain() const noexcept;

		bool setSwapchain(mref<smr<Swapchain>> swapchain_) noexcept;
	};
}
