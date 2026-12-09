/* Note: Order dependent */
#define VK_IMPL_PLATFORM
#include "../vkinc.hpp"
#undef None
/**/
#include <Engine.Common/stdafx.h>

#include "Application.hpp"
#include "../Debug/CommandLabelSink.hpp"

#include <Engine.Common/__macro.hpp>

import Engine.Common;
import Engine.Logging;

using namespace hg::engine::graphics;
using namespace hg;

Application::Application(mref<Application> other_) noexcept :
	_instance(std::exchange(other_._instance, nullptr)),
	_headless(other_._headless) {}

Application::~Application() {
	if (_instance) {
		destroy();
	}
}

ref<Application::this_type> Application::operator=(mref<Application> other_) noexcept {
	if (std::addressof(other_) != this) {
		_instance = std::exchange(other_._instance, nullptr);
		_headless = other_._headless;
	}
	return *this;
}

void Application::setup(const bool headless_, const ptr<const void> instanceNext_) {

	_headless = headless_;

	uint32_t count = 0;
	vkEnumerateInstanceLayerProperties(&count, nullptr);

	auto* layers = static_cast<VkLayerProperties*>(malloc(sizeof(VkLayerProperties) * count));
	vkEnumerateInstanceLayerProperties(&count, layers);

	auto vl = std::vector<VkLayerProperties>(count);
	for (uint32_t i = 0; i < count; i++)
		vl[i] = layers[i];

	free(layers);

	count = 0;
	vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);

	auto* props = static_cast<VkExtensionProperties*>(malloc(sizeof(VkExtensionProperties) * count));
	vkEnumerateInstanceExtensionProperties(nullptr, &count, props);

	std::vector<VkExtensionProperties> ve { count };
	for (uint32_t i = 0; i < count; i++)
		ve[i] = props[i];

	free(props);

	// Extensions
	auto extensions = getExtensions();

	// Chained validation features are only legal with the instance extension; skip it where the layer is missing
	const auto hasFeatures {
		instanceNext_ != nullptr &&
		static_cast<ptr<const VkBaseInStructure>>(instanceNext_)->sType == VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT
	};
	const auto hasLayer = std::ranges::any_of(vl, [](const auto& layer_) {
		return std::string_view { layer_.layerName } == "VK_LAYER_KHRONOS_validation";
	});
	auto featuresAppended = false;
	// The extension is provided by the layer, so the global list does not carry it
	if (hasFeatures && hasLayer && std::ranges::any_of(
		vk::enumerateInstanceExtensionProperties(std::string { "VK_LAYER_KHRONOS_validation" }),
		[](const auto& ext_) { return std::string_view { ext_.extensionName.data() } == VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME; }
	)) {
		extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
		featuresAppended = true;
	}

	// Validation requested by the caller enables the layer and its messenger extension in every build type
	auto enabledLayers = _validation;
	if (featuresAppended) {
		const auto has = [](const auto& list_, const std::string_view name_) {
			return std::ranges::any_of(list_, [&](ptr<const char> entry_) { return std::string_view { entry_ } == name_; });
		};
		if (not has(enabledLayers, "VK_LAYER_KHRONOS_validation")) {
			enabledLayers.push_back("VK_LAYER_KHRONOS_validation");
		}
		if (not has(extensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
			extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
		}
	}

	// Optional: GPU labels (non-Coarse tiers) use debug utils when the loader offers it; absent means labels are no-ops
	const auto hasName = [&](const std::string_view name_) {
		return std::ranges::any_of(extensions, [&](ptr<const char> entry_) { return std::string_view { entry_ } == name_; });
	};
	#if HELIOGRIM_TRACE_TIER != 0
	if (not hasName(VK_EXT_DEBUG_UTILS_EXTENSION_NAME) &&
		std::ranges::any_of(ve, [](const auto& e_) { return std::string_view { e_.extensionName } == VK_EXT_DEBUG_UTILS_EXTENSION_NAME; })) {
		extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	}
	#endif
	_debugUtils = hasName(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

	// Application
	vk::ApplicationInfo appInfo {
		"Project Game - Vulkan C++",
		0,
		"LunarG SDK",
		0,
		VK_API_VERSION_1_3
	};

	// Instance
	vk::InstanceCreateInfo instInfo {
		vk::InstanceCreateFlags(),
		&appInfo,
		UINT32_T(enabledLayers.size()),
		enabledLayers.data(),
		UINT32_T(extensions.size()),
		extensions.data(),
		// A skipped validation-features head keeps the rest of the caller's chain
		(hasFeatures && not featuresAppended) ? static_cast<ptr<const VkBaseInStructure>>(instanceNext_)->pNext : instanceNext_
	};

	try {
		vk::Instance instance {};
		const vk::Result res = vk::createInstance(&instInfo, nullptr, &instance);

		if (res != vk::Result::eSuccess) {
			throw std::runtime_error(std::to_string(static_cast<VkResult>(res)));
		}
		_instance = instance;
		if (_debugUtils) {
			CommandLabelSink::bind(_instance);
		}

		IM_DEBUG_LOG("Created vk::Instance successfully.");
	} catch (const std::exception& e_) {
		IM_DEBUG_LOG("Failed to create vk::Instance.");
		IM_CORE_ERROR(e_.what());
		if (_headless) {
			throw;
		}

		exit(-1);
	}
}

void Application::destroy() {
	vk::Instance { _instance }.destroy();
	_instance = nullptr;
}

Application::operator vk::Instance() const {
	return _instance;
}

bool Application::debugUtils() const noexcept {
	return _debugUtils;
}

bool Application::headless() const noexcept {
	return _headless;
}

Vector<const char*> Application::_validation = {
	#ifdef _DEBUG
	"VK_LAYER_KHRONOS_validation",
	"VK_LAYER_KHRONOS_synchronization2",
	"VK_LAYER_KHRONOS_shader_object"
	#endif
};

Vector<const char*> Application::getExtensions() {
	Vector<const char*> extensions;
	extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
	extensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);

	#if defined(VK_USE_PLATFORM_ANDROID_KHR)
	extensions.push_back(VK_KHR_ANDROID_SURFACE_EXTENSION_NAME);
	#elif defined(VK_USE_PLATFORM_MIR_KHR)
	extensions.push_back(VK_KHR_MIR_SURFACE_EXTENSION_NAME);
	#elif defined(VK_USE_PLATFORM_WAYLAND_KHR)
	extensions.push_back(VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME);
	#elif defined(VK_USE_PLATFORM_WIN32_KHR)
	extensions.push_back(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
	#elif defined(VK_USE_PLATFORM_XLIB_KHR)
	extensions.push_back(VK_KHR_XLIB_SURFACE_EXTENSION_NAME);
	#endif

	#ifdef _DEBUG
	extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	extensions.push_back(VK_EXT_DEBUG_REPORT_EXTENSION_NAME);
	#endif

	return extensions;
}
