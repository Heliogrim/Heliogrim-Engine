#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
#endif

namespace hg::engine::accel {
    enum class BindType {
        eUniformBuffer,
        eStorageBuffer,
        eTexture,
        eTextureSampler,
        eStorageImage
    };

    /**
     * @details Descriptors bound for a runtime-sized array (count 0), applied where the set layout is created and written.
     *	Applies to runtime arrays outside set 0; set-0 bounds come from BindlessSet::bounds().
     *	4 is the storage-image per-stage minimum, so another storage image in the same stage exceeds a minimum-spec device.
     *	The layout record keeps count 0; W15.1 declares the real bound (design 8.8 item 2).
     */
    inline constexpr u32 runtimeArrayBound = 4uL;

	/** Range of every set-0 layout, design 11.2; 64 B fits the 128 B minimum of maxPushConstantsSize. */
	inline constexpr u32 gpuDrivenPushSize = 64uL;

    struct BindElement {
        String id;
        BindType type;
        /** @details Descriptor count; 0 is a runtime array. */
        u32 count = 1uL;

        /** @returns The descriptor count the set layout and writes use. */
        [[nodiscard]] constexpr u32 boundCount() const noexcept {
            return count == 0uL ? runtimeArrayBound : count;
        }
    };

    struct BindGroup {
        Vector<BindElement> elements;
        ptr<void> drvAux;
    };

    struct PushConstant {
        StageFlags stages;
        u32 offset;
        u32 size;
    };

    struct BindLayout {
        Vector<BindGroup> groups;
        Vector<PushConstant> constants;
		/** Group 0 is the device's BindlessSet layout, borrowed; pushes use VK_SHADER_STAGE_ALL (design 11.2). */
		bool bindless = false;
    };
}
