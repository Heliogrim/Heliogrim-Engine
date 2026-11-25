#include "CompileVisitor.hpp"

#include "../Builder/BLinkVisitor.hpp"
#include "../Builder/Builder.hpp"
#include "../Builder/BuilderVisitor.hpp"
#include "../Builder/FLinkVisitor.hpp"
#include "../Builder/LinkMode.hpp"
#include "../Builder/Linker.hpp"
#include "../Compile/CompileRequest.hpp"
#include "../Compile/CompileVisitor.hpp"
#include "../Compile/RenderGraphCompiler.hpp"
#include "../CompileGraph.hpp"
#include "../Component/AnchorComponent.hpp"
#include "../Component/BarrierComponent.hpp"
#include "../Component/Component.hpp"
#include "../Component/ProviderComponent.hpp"
#include "../Component/RuntimeComponent.hpp"
#include "../Debug/DebugVisitor.hpp"
#include "../Memory/GraphNodeAllocator.hpp"
#include "../Node/Auxiliary.hpp"
#include "../Node/Compile/CompileBinNode.hpp"
#include "../Node/Compile/CompileSubpassNode.hpp"
#include "../Node/CompileNode.hpp"
#include "../Node/Node.hpp"
#include "../Node/Runtime/AnchorNode.hpp"
#include "../Node/Runtime/BarrierNode.hpp"
#include "../Node/Runtime/BinNode.hpp"
#include "../Node/Runtime/ConvergeNode.hpp"
#include "../Node/Runtime/DivergeNode.hpp"
#include "../Node/Runtime/Helper/VkDescriptorWriter.hpp"
#include "../Node/Runtime/ProviderNode.hpp"
#include "../Node/Runtime/SLNode.hpp"
#include "../Node/Runtime/SelectorNode.hpp"
#include "../Node/Runtime/SubpassNode.hpp"
#include "../Node/RuntimeNode.hpp"
#include "../Pass/CompilePass.hpp"
#include "../Pass/CompilePassContext.hpp"
#include "../Pass/ExecutionPass.hpp"
#include "../Pass/ExecutionPassContext.hpp"
#include "../Pass/IterationPass.hpp"
#include "../Pass/IterationPassContext.hpp"
#include "../Pass/RenderGraphPass.hpp"
#include "../Pass/ResolvePass.hpp"
#include "../Pass/ResolvePassContext.hpp"
#include "../RuntimeGraph.hpp"
#include "../SubPass.hpp"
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

void CompileVisitor::operator()(cref<Node> node_) {
	return node_.rtraverse(*this);
}

void CompileVisitor::operator()(cref<AnchorNode> node_) {

	auto allocated = make_smr<AnchorNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(cref<BarrierNode> node_) {

	auto allocated = make_smr<BarrierNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(cref<ConvergeNode> node_) {

	auto allocated = make_smr<ConvergeNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(cref<DivergeNode> node_) {

	auto allocated = make_smr<DivergeNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(cref<SelectorNode> node_) {

	auto allocated = make_smr<SelectorNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(cref<ProviderNode> node_) {

	auto allocated = make_smr<ProviderNode>();
	Builder::insertNode(
		std::as_const(*_target).begin(),
		_target->begin()->getNext().get(),
		std::move(allocated),
		_target
	);

	Visitor::operator()(node_);
}

void CompileVisitor::operator()(cref<SubPassNodeBase> node_) {
	assert(false);
}

void CompileVisitor::operator()(cref<CompileNode> node_) {

	const CompilePassContext context {};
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
