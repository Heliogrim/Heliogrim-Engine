#pragma once

#include "Inherit/ClassMetaBase.hpp"
#include "Inherit/Concept.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	/**/

	template <CompleteType TargetType_, CompleteType SrcType_, bool Secure_ = true> requires
		ClassHasMeta<TargetType_> && ClassHasMeta<SrcType_> && std::derived_from<SrcType_, TargetType_>
	ptr<TargetType_> Cast(ptr<SrcType_> src_) noexcept {
		// We can safely up-cast straight forward
		return static_cast<ptr<TargetType_>>(src_);
	}

	template <CompleteType TargetType_, CompleteType SrcType_, bool Secure_ = true> requires
		ClassHasMeta<TargetType_> && ClassHasMeta<SrcType_> && HasOwnMetaClass<TargetType_> &&
		(not std::derived_from<SrcType_, TargetType_>)
	ptr<TargetType_> Cast(ptr<SrcType_> src_) noexcept {
		// We need to do some runtime checks to ensure cast hierarchy
		if constexpr (Secure_) {
			return src_ != nullptr && src_->getMetaClass()->template is<TargetType_>() ?
				static_cast<ptr<TargetType_>>(src_) :
				nullptr;
		} else {
			return static_cast<ptr<TargetType_>>(src_);
		}
	}

	template <CompleteType TargetType_, CompleteType SrcType_, bool Secure_ = true> requires
		ClassHasMeta<TargetType_> && ClassHasMeta<SrcType_> && HasOwnMetaClass<TargetType_> &&
		(not std::derived_from<SrcType_, TargetType_>)
	ptr<const TargetType_> Cast(const ptr<const SrcType_> src_) noexcept {
		// We need to do some runtime checks to ensure cast hierarchy
		if constexpr (Secure_) {
			return src_ != nullptr && src_->getMetaClass()->template is<TargetType_>() ?
				static_cast<const ptr<const TargetType_>>(src_) :
				nullptr;
		} else {
			return static_cast<const ptr<const TargetType_>>(src_);
		}
	}

	/** Aliasing shared pointer to `src_` as `TargetType_`, or null if `src_` is null or not a `TargetType_`. */
	template <CompleteType TargetType_, CompleteType SrcType_, bool Secure_ = true> requires
		ClassHasMeta<TargetType_> && ClassHasMeta<SrcType_>
	[[nodiscard]] sptr<TargetType_> Cast(cref<sptr<SrcType_>> src_) noexcept {
		const auto target = Cast<TargetType_, SrcType_, Secure_>(src_.get());
		return target != nullptr ? sptr<TargetType_> { src_, target } : nullptr;
	}
}

/**/

namespace hg {
	template <
		CompleteType TargetType_,
		CompleteType SrcType_,
		bool Secure_ = true
	> requires
		ClassHasMeta<TargetType_> &&
		HasOwnMetaClass<TargetType_> &&
		ClassHasMeta<typename SrcType_::value_type> &&
		(not std::derived_from<typename SrcType_::value_type, TargetType_>)
	[[nodiscard]] nmpt<std::conditional_t<
		std::is_const_v<typename SrcType_::value_type>, const TargetType_, TargetType_
	>> Cast(
		const SrcType_ src_
	) noexcept {
		using target_type = std::conditional_t<
			std::is_const_v<typename SrcType_::value_type>,
			const TargetType_,
			TargetType_
		>;

		if constexpr (Secure_) {
			return src_.get() != nullptr && src_->getMetaClass()->template is<TargetType_>() ?
				nmpt<target_type> { static_cast<const ptr<target_type>>(src_.get()) } :
				nmpt<target_type> { nullptr };
		} else {
			return nmpt<target_type> { static_cast<const ptr<target_type>>(src_.get()) };
		}
	}
}
