#pragma once

#include "PollRate.hpp"
#include "SourceNode.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	template <class T_>
	class Source {
	public:
		using value_type = T_;

	public:
		explicit Source(sptr<SourceNode<T_>> node_) noexcept :
			_node(std::move(node_)) {}

	private:
		sptr<SourceNode<T_>> _node;

	public:
		[[nodiscard]] bool read(ref<T_> into_) const {
			return _node->read(into_);
		}

		[[nodiscard]] Opt<PollRate> rate(const PollRate fallback_) const noexcept {
			return _node->rate(fallback_);
		}

		void subscribe(ref<const sptr<BindingBase>> binding_) const {
			_node->subscribe(binding_);
		}
	};
}
