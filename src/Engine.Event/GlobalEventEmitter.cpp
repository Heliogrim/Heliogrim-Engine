import Engine.Event;

using namespace hg;

GlobalEventEmitter::GlobalEventEmitter() noexcept :
    _mapMtx(),
    _emitter() {}

GlobalEventEmitter::~GlobalEventEmitter() noexcept {
    tidy();
}

void GlobalEventEmitter::tidy() noexcept {
    DenseMap<event_type_id, ptr<EventEmitter>> dead {};

    {
        concurrent::SpinLock lck { _mapMtx };
        dead.swap(_emitter);
    }

    // Emitter destructors run outside the lock.
    for (const auto& entry : dead) {
        delete entry.second;
    }
}
