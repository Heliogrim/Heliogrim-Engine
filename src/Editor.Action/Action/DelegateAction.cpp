#include "DelegateAction.hpp"

using namespace hg::editor;
using namespace hg;

namespace {
	[[nodiscard]] DelegateAction::fallible_type toFallible(mref<DelegateAction::delegate_type> delegate_) {
		if (not delegate_) {
			return {};
		}

		return [delegate = std::move(delegate_)]() -> Result<void, std::runtime_error> {
			delegate();
			return Expected<void> {};
		};
	}
}

DelegateAction::DelegateAction(mref<delegate_type> fwd_, mref<delegate_type> bwd_) :
	DelegateAction(toFallible(std::move(fwd_)), toFallible(std::move(bwd_))) {}

DelegateAction::DelegateAction(mref<fallible_type> fwd_, mref<fallible_type> bwd_) :
	InheritMeta(),
	_fwd(std::move(fwd_)),
	_bwd(std::move(bwd_)) {}

DelegateAction::~DelegateAction() = default;

void DelegateAction::store(mref<delegate_type> fwd_, mref<delegate_type> bwd_) {
	_fwd = toFallible(std::move(fwd_));
	_bwd = toFallible(std::move(bwd_));
}

bool DelegateAction::isReversible() const noexcept {
	return _bwd != nullptr;
}

Result<void, std::runtime_error> DelegateAction::apply() {
	setRunning();
	auto result = _fwd();
	_applyFailed = not result.has_value();
	setFinished();
	return result;
}

Result<void, std::runtime_error> DelegateAction::revoke() {
	if (_applyFailed) {
		return Expected<void> {};
	}

	return Unexpected { std::runtime_error { "Unable to revoke delegate actions." } };
}

Result<void, std::runtime_error> DelegateAction::undo() {
	setRunning();
	auto result = _bwd();
	setFinished();
	return result;
}
