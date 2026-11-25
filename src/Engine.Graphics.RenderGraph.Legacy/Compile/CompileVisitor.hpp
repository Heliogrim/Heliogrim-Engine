#pragma once

#include "../RuntimeGraph.hpp"
#include "../Visitor/Visitor.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
#endif

namespace hg::engine::render::graph::legacy {
	class CompileVisitor final :
		public Visitor {
	public:
		using this_type = CompileVisitor;

	public:
		CompileVisitor(mref<nmpt<RuntimeGraph>> target_) noexcept;

		~CompileVisitor() noexcept override = default;

	private:
		nmpt<RuntimeGraph> _target;

	public:
		void operator()(ref<const Node> node_) override;

	public:
		void operator()(ref<const AnchorNode> node_) override;

		void operator()(ref<const BarrierNode> node_) override;

		void operator()(ref<const ConvergeNode> node_) override;

		void operator()(ref<const DivergeNode> node_) override;

		void operator()(ref<const SelectorNode> node_) override;

		void operator()(ref<const ProviderNode> node_) override;

		void operator()(ref<const SubPassNodeBase> node_) override;

	public:
		void operator()(ref<const CompileNode> node_) override;
	};
}
