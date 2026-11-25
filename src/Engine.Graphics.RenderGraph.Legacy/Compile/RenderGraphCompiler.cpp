#include "RenderGraphCompiler.hpp"

#include "CompileVisitor.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Graphics.RenderGraph;

using namespace hg::engine::render::graph::legacy;
using namespace hg::engine::render::graph;
using namespace hg;

uptr<RuntimeGraph> RenderGraphCompiler::operator()(mref<CompileRequest> request_) const {

	if (request_.targetSymbols.empty()) {
		return nullptr;
	}

	for (const auto& target : request_.targetSymbols) {

		auto exists = false;
		for (const auto& provision : request_.graph->expectedProvision()) {

			if (
				provision.symbol->scope == target->scope &&
				provision.symbol->name == target->name
			) {
				exists = true;
				break;
			}
		}

		if (!exists) {
			::hg::breakpoint();
			return nullptr;
		}
	}

	/**/

	auto runtime = make_uptr<RuntimeGraph>();
	auto visitor = graph::legacy::CompileVisitor(runtime.get());

	request_.graph->reverse(visitor);

	return runtime;
}
