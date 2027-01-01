module;

module Engine.ACS.Reactor;

import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

ReactorBuilder::ReactorBuilder(ref<ReactorRegistry> registry_, const size_t index_) noexcept :
	_registry(std::addressof(registry_)),
	_index(index_) {}

ref<ReactorBuilder> ReactorBuilder::maxDt(const f32 seconds_) {
	decl().maxDt = SomeVal<f32>(seconds_);
	return *this;
}

ref<ReactorBuilder> ReactorBuilder::feedback() {
	if (decl().emits.empty()) {
		decl().feedbackWithoutEmit = true;

	} else {
		decl().emits.back().feedback = true;
	}
	return *this;
}

ref<ReactorBuilder> ReactorBuilder::mount(const ReactorStage stages_) {
	decl().mounts = static_cast<u8>(stages_);
	return *this;
}

ref<ReactorDecl> ReactorBuilder::decl() const noexcept {
	return _registry->_decls[_index];
}

ref<ReactorBuilder> ReactorBuilder::emitsMember(ref<const MemberKey> key_) {
	if (const auto id = _registry->_messages->find(key_)) {
		return emitsResolved(*id);
	}

	decl().emits.push_back(EmitDecl { unresolvedMessage, false, key_ });
	return *this;
}

ref<ReactorBuilder> ReactorBuilder::emitsResolved(const MessageId message_) {
	decl().emits.push_back(EmitDecl { message_, false });
	return *this;
}

ReactorRegistry::ReactorRegistry(ref<MessageTable> messages_) :
	_messages(std::addressof(messages_)) {}

void ReactorRegistry::order(const OrderPair pair_) {
	_order.push_back(pair_);
}

std::span<const ReactorDecl> ReactorRegistry::decls() const noexcept {
	return _decls;
}

std::span<const OrderPair> ReactorRegistry::orderPairs() const noexcept {
	return _order;
}

std::span<const FlagTag> ReactorRegistry::flags() const noexcept {
	return _flags;
}

ref<const MessageTable> ReactorRegistry::messages() const noexcept {
	return *_messages;
}
