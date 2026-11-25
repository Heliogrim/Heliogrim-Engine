#include "CompileVisitor.hpp"

#include "../CompileGraph.hpp"
#include "../RuntimeGraph.hpp"
#include "../SubPass.hpp"
#include "../Builder/BLinkVisitor.hpp"
#include "../Builder/Builder.hpp"
#include "../Builder/BuilderVisitor.hpp"
#include "../Builder/FLinkVisitor.hpp"
#include "../Builder/Linker.hpp"
#include "../Builder/LinkMode.hpp"
#include "../Compile/CompileRequest.hpp"
#include "../Compile/RenderGraphCompiler.hpp"
#include "../Component/AnchorComponent.hpp"
#include "../Component/BarrierComponent.hpp"
#include "../Component/Component.hpp"
#include "../Component/ProviderComponent.hpp"
#include "../Component/RuntimeComponent.hpp"
#include "../Debug/DebugVisitor.hpp"
#include "../Memory/GraphNodeAllocator.hpp"
#include "../Node/Auxiliary.hpp"
#include "../Node/CompileNode.hpp"
#include "../Node/Node.hpp"
#include "../Node/RuntimeNode.hpp"
#include "../Node/Compile/CompileBinNode.hpp"
#include "../Node/Compile/CompileSubpassNode.hpp"
#include "../Node/Runtime/AnchorNode.hpp"
#include "../Node/Runtime/BarrierNode.hpp"
#include "../Node/Runtime/BinNode.hpp"
#include "../Node/Runtime/ConvergeNode.hpp"
#include "../Node/Runtime/DivergeNode.hpp"
#include "../Node/Runtime/ProviderNode.hpp"
#include "../Node/Runtime/SelectorNode.hpp"
#include "../Node/Runtime/SLNode.hpp"
#include "../Node/Runtime/SubpassNode.hpp"
#include "../Node/Runtime/Helper/VkDescriptorWriter.hpp"
#include "../Pass/CompilePass.hpp"
#include "../Pass/CompilePassContext.hpp"
#include "../Pass/ExecutionPass.hpp"
#include "../Pass/ExecutionPassContext.hpp"
#include "../Pass/IterationPass.hpp"
#include "../Pass/IterationPassContext.hpp"
#include "../Pass/RenderGraphPass.hpp"
#include "../Pass/ResolvePass.hpp"
#include "../Pass/ResolvePassContext.hpp"
#include "../Symbol/Observed.hpp"
#include "../Symbol/ScopedSymbolContext.hpp"
#include "../Symbol/Subscribed.hpp"
#include "../Symbol/SymbolContext.hpp"
#include "../Symbol/SymbolizedResource.hpp"
#include "../Visitor/Visitor.hpp"

#include <cassert>

/**/

import Engine.Accel.Compile;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Reflect;
/**/

using namespace hg::engine::render::graph::legacy;
using namespace hg::engine::render::graph;
using namespace hg;

/**/

CompileVisitor::CompileVisitor(mref<nmpt<RuntimeGraph>> target_) noexcept :
	Visitor(),
	_target(std::move(target_)) {}

void CompileVisitor::operator()(ref<const Node> node_) {
	return node_.rtraverse(*this);
}

void CompileVisitor::operator()(ref<const AnchorNode> node_) {

	auto allocated = make_smr<AnchorNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(ref<const BarrierNode> node_) {

	auto allocated = make_smr<BarrierNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(ref<const ConvergeNode> node_) {

	auto allocated = make_smr<ConvergeNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(ref<const DivergeNode> node_) {

	auto allocated = make_smr<DivergeNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(ref<const SelectorNode> node_) {

	auto allocated = make_smr<SelectorNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(ref<const ProviderNode> node_) {

	auto allocated = make_smr<ProviderNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(ref<const SubPassNodeBase> node_) {
	assert(false);
}

void CompileVisitor::operator()(ref<const CompileNode> node_) {

	const auto context = CompilePassContext {};
	auto compiled = node_.compile(context);

	if (compiled.operator bool()) {
		Builder::insertNode(
			std::as_const(*_target).begin(),
			_target->begin()->getNext().get(),
			make_smr(std::move(compiled)),
			_target
		);
	}

	this->operator()(static_cast<cref<Node>>(node_));
}
