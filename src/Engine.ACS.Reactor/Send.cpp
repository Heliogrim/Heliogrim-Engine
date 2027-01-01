module;

module Engine.ACS.Reactor;

import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	thread_local ptr<SendScope> currentScope = nullptr;
	std::atomic<u64> noScope {0uLL};
}

SendScope::SendScope(
	ref<const MessageTable> table_,
	ref<SendShard> shard_,
	const Target source_,
	ref<SendCounters> counters_
) noexcept :
	_table(std::addressof(table_)),
	_shard(std::addressof(shard_)),
	_counters(std::addressof(counters_)),
	_sender(Sender { .source = source_ }),
	_previous(currentScope),
	_thread(std::this_thread::get_id()) {
	currentScope = this;
}

SendScope::~SendScope() {
	checkThread();
	::hg::assertd(currentScope == this);
	currentScope = _previous;
}

void SendScope::setKey(const u64 key_) noexcept {
	_sender.key = key_;
}

ptr<SendScope> SendScope::current() noexcept {
	return currentScope;
}

u64 SendScope::noScopeSends() noexcept {
	return noScope.load(std::memory_order_relaxed);
}

void SendScope::countNoScope() noexcept {
	noScope.fetch_add(1uLL, std::memory_order_relaxed);
}

void SendScope::checkThread() const noexcept {
	::hg::assertd(_thread == std::this_thread::get_id());
}
