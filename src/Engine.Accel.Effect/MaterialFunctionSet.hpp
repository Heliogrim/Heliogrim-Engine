#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
#endif

namespace hg::engine::accel {
	/** One finished ASL module: static values fixed, one of `surface` or `coverage`, no bindings, no toggles. No body is redefinable, so it replaces a stage's default. `functionsOf` establishes this, not the constructor. */
	class MaterialFunctionSet {
	public:
		explicit MaterialFunctionSet(mref<smr<const lang::ir::Module>> module_);

	private:
		smr<const lang::ir::Module> _module;
		u64 _hash {};

	public:
		[[nodiscard]] ref<const lang::ir::Module> module() const noexcept;

		/** Content hash of the module, computed once in the constructor; stable across runs. */
		[[nodiscard]] u64 hash() const noexcept;
	};

	struct MaterialFunctionSetRef {
		/** Never null. */
		smr<const MaterialFunctionSet> set;

		/** By content hash, the same rule as for shader keys. */
		[[nodiscard]] bool operator==(ref<const MaterialFunctionSetRef> other_) const noexcept;
	};
}
