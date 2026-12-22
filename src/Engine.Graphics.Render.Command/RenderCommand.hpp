#pragma once

#include "RenderCommandTranslator.hpp"
#include "Commands/__fwd.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
	template <typename... Types_>
	struct TypeList {
		constexpr static size_t size = sizeof...(Types_);

		template <size_t Idx_>
		using at = std::tuple_element_t<Idx_, std::tuple<Types_...>>;
	};

	/**
	 * Closed set of concrete commands; single source of truth for `RenderCommand::kind`.
	 */
	using CommandSet = TypeList<
		BeginRCmd,
		BeginAccelerationPassRCmd,
		BeginSubPassRCmd,
		NextSubpassRCmd,
		EndSubPassRCmd,
		EndAccelerationPassRCmd,
		EndRCmd,
		BindPipelineRCmd,
		BindPipelineRefRCmd,
		BindResourceTableRCmd,
		BindIndexBufferRCmd,
		BindSkeletalMeshRCmd,
		BindStaticMeshRCmd,
		BindStorageBufferRCmd,
		BindTextureRCmd,
		BindTextureSamplerRCmd,
		BindUniformBufferRCmd,
		BindVertexBufferRCmd,
		DrawMeshRCmd,
		DrawSkeletalMeshRCmd,
		DrawDispatchRCmd,
		DrawDispatchIndirectRCmd,
		DispatchRCmd,
		DispatchIndirectRCmd,
		BeginRenderingRCmd,
		EndRenderingRCmd,
		BarrierRCmd,
		LambdaRCmd,
		AttachResourceRCmd,
		BindImageRCmd,
		BindMaterialImageRCmd,
		BindBufferRCmd,
		BindSamplerRCmd,
		BindUniformDataRCmd,
		PushConstantsRCmd,
		CopyRCmd,
		CopyBufferRCmd,
		BlitRCmd,
		ScissorRCmd,
		UploadBufferRCmd,
		FillBufferRCmd,
		DrawIndexedIndirectCountRCmd,
		ResetTimestampsRCmd,
		WriteTimestampRCmd
	>;

	static_assert(CommandSet::size < 0xFFuz, "kind 0xFF is the unset sentinel");

	template <typename Type_, typename... Types_>
	[[nodiscard]] consteval size_t indexOfImpl(TypeList<Types_...>) noexcept {
		constexpr bool same[] = { std::is_same_v<Type_, Types_>... };
		for (size_t idx = 0; idx < sizeof...(Types_); ++idx) {
			if (same[idx]) {
				return idx;
			}
		}
		return sizeof...(Types_);
	}

	template <typename Type_, typename List_>
	constexpr size_t indexOf = indexOfImpl<Type_>(List_ {});

	template <typename Type_>
	concept IsCommandListed = indexOf<Type_, CommandSet> < CommandSet::size;

	class RenderCommand {
	public:
		using this_type = RenderCommand;

	public:
		constexpr RenderCommand() noexcept = default;

		constexpr ~RenderCommand() noexcept = default;

	public:
		nmpt<RenderCommand> next;
		u8 kind = 0xFFui8;
	};

	template <typename Type_>
	concept IsRenderCommand = std::derived_from<Type_, RenderCommand> &&
		std::is_nothrow_destructible_v<Type_> &&
		IsCommandListed<Type_>;
}
