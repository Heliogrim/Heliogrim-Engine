#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render {
	/**
	 * Identifies one render target to its renderer.
	 *
	 * Unique per render target for the process lifetime and never reused, because a release may be retried after the
	 * target is gone. Only `generate_render_target_key` makes one.
	 */
	struct RenderTargetKey {
	public:
		using this_type = RenderTargetKey;

		friend RenderTargetKey generate_render_target_key();

	private:
		constexpr explicit RenderTargetKey(const u32 value_) noexcept :
			_value(value_) {}

	public:
		[[nodiscard]] constexpr u32 value() const noexcept {
			return _value;
		}

		constexpr bool operator==(const RenderTargetKey&) const noexcept = default;

	private:
		u32 _value;
	};

	/** The only source of render target keys. */
	[[nodiscard]] RenderTargetKey generate_render_target_key();
}

namespace std {
	template <>
	struct hash<::hg::engine::render::RenderTargetKey> {
		[[nodiscard]] constexpr std::size_t operator()(const ::hg::engine::render::RenderTargetKey& value_) const noexcept {
			return std::hash<::hg::u32> {}(value_.value());
		}
	};
}
