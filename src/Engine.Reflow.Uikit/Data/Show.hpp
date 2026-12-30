#pragma once

#include "../Atom/Layout/VerticalLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Asserts;
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Keeps the child of a condition in its host while the condition holds, and outside the tree while not.
	 */
	template <class Make_>
	class ShowBinding final :
		public BindingBase {
	public:
		ShowBinding(ref<VerticalLayout> host_, Source<bool> when_, Make_ make_) :
			BindingBase(host_, "shown"),
			_host(host_),
			_when(std::move(when_)),
			_make(std::move(make_)) {}

	private:
		VerticalLayout& _host;
		Source<bool> _when;
		Make_ _make;
		/* Kept while hidden, so that its values return */
		sptr<Widget> _child;

	private:
		/** A missing value hides. */
		[[nodiscard]] bool shows() const {
			auto value = false;
			return _when.read(value) && value;
		}

		void evaluate() override {
			const auto show = shows();
			if (not isAttached() || show != _host.children()->empty()) {
				return;
			}

			if (show) {
				if (_child == nullptr) {
					_child = _make();
					::hg::assertd(_child != nullptr);
				}
				/* A host unmounted by make_ gets the child after its remount. */
				if (isAttached()) {
					_host.addChild(_child);
				}
				return;
			}

			/* A commit listener may turn the condition back or unmount the host. */
			settleEdits(_child);
			if (not isAttached() || shows()) {
				return;
			}

			moveFocusOut(_child);
			if (isAttached()) {
				_host.removeChild(_child);
			}
		}

		[[nodiscard]] Opt<PollRate> rate() const noexcept override {
			return _when.rate(PollRate::eHz4);
		}
	};

	/** make_ runs once, at the first show. The node has no child and no size while hidden. */
	template <class Make_>
	[[nodiscard]] sptr<VerticalLayout> makeShow(Source<bool> when_, Make_ make_) {
		auto node = make_sptr<VerticalLayout>();
		node->set<attr::FlexLayout::rowGap>(0.F);
		auto binding = make_sptr<ShowBinding<Make_>>(*node, when_, std::move(make_));
		when_.subscribe(binding);
		node->setBinding(std::move(binding));
		return node;
	}
}
