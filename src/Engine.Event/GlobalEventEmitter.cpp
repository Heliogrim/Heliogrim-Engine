import Engine.Event;

using namespace hg;

GlobalEventEmitter::GlobalEventEmitter() noexcept :
    _mapMtx(),
    _emitter() {}

GlobalEventEmitter::~GlobalEventEmitter() noexcept {
    tidy();
}

void GlobalEventEmitter::tidy() noexcept {
    auto dead = DenseMap<event_type_id, ptr<EventEmitter>> {};

    withLock(_mapMtx, [&] { dead.swap(_emitter); });

    // Emitter destructors run outside the lock.
    for (const auto& entry : dead) {
        delete entry.second;
    }
}
