#include "ExceptionAnchor.hpp"

import Engine.Async;
import Engine.Common;
import Engine.Reflect.Utils;
import Engine.Storage.Action;
import std;
import tl.expected;
import tl.optional;
import vulkan;

/**/

template void hg::engine::describe(const std::bad_alloc&);
template void hg::engine::describe(const std::bad_array_new_length&);
template void hg::engine::describe(const std::bad_cast&);
template void hg::engine::describe(const std::bad_variant_access&);
template void hg::engine::describe(const std::bad_weak_ptr&);
template void hg::engine::describe(const std::filesystem::filesystem_error&);
template void hg::engine::describe(const std::format_error&);
template void hg::engine::describe(const std::future_error&);
template void hg::engine::describe(const std::ios_base::failure&);
template void hg::engine::describe(const std::logic_error&);
template void hg::engine::describe(const std::out_of_range&);
template void hg::engine::describe(const std::overflow_error&);
template void hg::engine::describe(const std::runtime_error&);
template void hg::engine::describe(const std::system_error&);

/**/

template void hg::engine::describe(const tl::bad_optional_access&);
template void hg::engine::describe(const tl::bad_expected_access<hg::Broken>&);
template void hg::engine::describe(
	const tl::bad_expected_access<hg::Variant<
		hg::engine::storage::AccessError,
		hg::IllegalArgumentError,
		hg::IllegalTypeError>>&
);

/**/

template void hg::engine::describe(const vk::CompressionExhaustedEXTError&);
template void hg::engine::describe(const vk::DeviceLostError&);
template void hg::engine::describe(const vk::ExtensionNotPresentError&);
template void hg::engine::describe(const vk::FeatureNotPresentError&);
template void hg::engine::describe(const vk::FormatNotSupportedError&);
template void hg::engine::describe(const vk::FragmentationError&);
template void hg::engine::describe(const vk::FragmentedPoolError&);
template void hg::engine::describe(const vk::ImageUsageNotSupportedKHRError&);
template void hg::engine::describe(const vk::IncompatibleDisplayKHRError&);
template void hg::engine::describe(const vk::IncompatibleDriverError&);
template void hg::engine::describe(const vk::InitializationFailedError&);
template void hg::engine::describe(const vk::InvalidDrmFormatModifierPlaneLayoutEXTError&);
template void hg::engine::describe(const vk::InvalidExternalHandleError&);
template void hg::engine::describe(const vk::InvalidOpaqueCaptureAddressError&);
template void hg::engine::describe(const vk::InvalidShaderNVError&);
template void hg::engine::describe(const vk::InvalidVideoStdParametersKHRError&);
template void hg::engine::describe(const vk::LayerNotPresentError&);
template void hg::engine::describe(const vk::LogicError&);
template void hg::engine::describe(const vk::MemoryMapFailedError&);
template void hg::engine::describe(const vk::NativeWindowInUseKHRError&);
template void hg::engine::describe(const vk::NotEnoughSpaceKHRError&);
template void hg::engine::describe(const vk::NotPermittedError&);
template void hg::engine::describe(const vk::OutOfDateKHRError&);
template void hg::engine::describe(const vk::OutOfDeviceMemoryError&);
template void hg::engine::describe(const vk::OutOfHostMemoryError&);
template void hg::engine::describe(const vk::OutOfPoolMemoryError&);
template void hg::engine::describe(const vk::PresentTimingQueueFullEXTError&);
template void hg::engine::describe(const vk::SurfaceLostKHRError&);
template void hg::engine::describe(const vk::SystemError&);
template void hg::engine::describe(const vk::TooManyObjectsError&);
template void hg::engine::describe(const vk::UnknownError&);
template void hg::engine::describe(const vk::ValidationFailedError&);
template void hg::engine::describe(const vk::VideoPictureLayoutNotSupportedKHRError&);
template void hg::engine::describe(const vk::VideoProfileCodecNotSupportedKHRError&);
template void hg::engine::describe(const vk::VideoProfileFormatNotSupportedKHRError&);
template void hg::engine::describe(const vk::VideoProfileOperationNotSupportedKHRError&);
template void hg::engine::describe(const vk::VideoStdVersionNotSupportedKHRError&);
