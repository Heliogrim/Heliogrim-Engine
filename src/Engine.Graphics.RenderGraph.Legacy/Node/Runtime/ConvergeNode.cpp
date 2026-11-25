#include "ConvergeNode.hpp"

#include "../../Visitor/Visitor.hpp"

import Engine.Common;

using namespace hg::engine::render::graph::legacy;
using namespace hg::engine::render::graph;
using namespace hg;

ConvergeNode::ConvergeNode() noexcept :
    RuntimeNode(make_smr<Auxiliary>()) {}

void ConvergeNode::accept(ref<Visitor> visitor_) const {
    visitor_(*this);
}

void ConvergeNode::traverse(ref<Visitor> visitor_) const {
    _next->accept(visitor_);
}

void ConvergeNode::rtraverse(ref<Visitor> visitor_) const {
    auto prev = _prev;
    for (const auto& parent : prev) {
        parent->accept(visitor_);
    }
}

void ConvergeNode::setNext(mref<smr<Node>> next_) {
    _next = std::move(next_);
}

smr<Node> ConvergeNode::getNext() const noexcept {
    return _next;
}

void ConvergeNode::addPrev(mref<nmpt<const Node>> prev_) {
    _prev.push_back(std::move(prev_));
}

void ConvergeNode::setPrev(mref<Vector<nmpt<const Node>>> prev_) {
    _prev = std::move(prev_);
}

void ConvergeNode::removePrev(cref<nmpt<const Node>> prev_) {
    _prev.erase(
        std::remove_if(
            _prev.begin(),
            _prev.end(),
            [prev_](const auto node_) {
                return node_ == prev_;
            }
        ),
        _prev.end()
    );
}

cref<Vector<nmpt<const Node>>> ConvergeNode::getPrev() const noexcept {
    return _prev;
}

IterationResult ConvergeNode::iterate(cref<IterationPassContext> ctx_) noexcept {
    return IterationResultBits::eNone;
}

IterationResult ConvergeNode::resolve(cref<ResolvePassContext> ctx_) noexcept {
    return IterationResultBits::eNone;
}

IterationResult ConvergeNode::execute(cref<ExecutionPassContext> ctx_) noexcept {
    return IterationResultBits::eNone;
}
