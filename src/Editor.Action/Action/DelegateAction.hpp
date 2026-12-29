#pragma once

#include "SimpleAction.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

namespace hg::editor {
	class DelegateAction :
		public InheritMeta<DelegateAction, SimpleAction> {
	public:
		using this_type = DelegateAction;
		using delegate_type = std::function<void()>;
		// A delegate that returns an error must have changed nothing.
		using fallible_type = std::function<Result<void, std::runtime_error>()>;

	public:
		DelegateAction() noexcept = default;

		DelegateAction(mref<delegate_type> fwd_, mref<delegate_type> bwd_);

		DelegateAction(mref<fallible_type> fwd_, mref<fallible_type> bwd_);

		~DelegateAction() override;

	private:
		fallible_type _fwd;
		fallible_type _bwd;
		bool _applyFailed { false };

	public:
		void store(mref<delegate_type> fwd_, mref<delegate_type> bwd_);

	public:
		[[nodiscard]] bool isReversible() const noexcept override;

	public:
		Result<void, std::runtime_error> apply() override;

		Result<void, std::runtime_error> revoke() override;

		Result<void, std::runtime_error> undo() override;
	};
}
