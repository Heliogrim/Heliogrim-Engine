------------------------ MODULE SparseTextureLiveViews ------------------------
(* Live-view count of a pooled texture atlas: SparseTexture::_liveViews
   (SparseTexture.cpp makeView ++, SparseTextureView.cpp destructor --),
   GlobalResourcePool::allocateSparseTexture / releaseSparseTexture /
   releaseOwnedTexture (Pool/GlobalResourcePool.cpp) and its callers in
   Engine.Graphics.Loader/Texture/TextureTransformer.cpp (AtlasRelease, the
   eviction hop: drop the view, then release the atlas by its stale address).
   Sequential consistency only: every access is a seq_cst default operator
   (`++`, `--`, `load()`), so Relacy is not required for this counter.

   One atlas address, reused: `gen` names the object living there. Steps:
   - Alloc: the `_atlasLock` hold that pushes a new atlas and makes its first
     view (the pin before the unlock). allocateSparseTexture never reuses an
     atlas today (`atlas = nullptr`), so a new object needs the address free.
   - Derive: makeView outside the lock, from a view some thread holds (the
     resource's published view under its guard, or `full`), so count >= 1.
   - Drop: ~SparseTextureView, the decrement is its last access to the atlas;
     the thread then owes a release by address (`stale`).
   - Release: the `_atlasLock` hold of releaseSparseTexture: found by address,
     freed when the count reads 0. The destroy after the unlock is folded in:
     nothing reaches an unlinked atlas with no view.
   Mutation (CONSTANT): "none" = the code; "m1" the first view is made after
   the unlock (the comment "Pinned before the unlock"); "m2" release ignores
   the count.
   Assumed: every view owner calls releaseOwnedTexture after dropping its view
   (TextureResource's free fn, AtlasRelease, the eviction hop).
   Not modelled: the registry walk over pools (`registryLock`, one pool here).
   Runs (TLC, -workers 4, Threads={t1,t2,t3}, MaxGen=3, MaxHeld=2, MaxOps=3):
   base (SparseTextureLiveViews.cfg): no error (NoUseAfterFree, CountConsistent,
     NoLeak, deadlock), 8,204 distinct states, 1 s
   m1 (SparseTextureLiveViewsM1.cfg): Invariant NoUseAfterFree is violated (a
     stale release frees the new atlas at the reused address before its pin), 0 s
   m2 (SparseTextureLiveViewsM2.cfg): Invariant NoUseAfterFree is violated, 0 s *)
EXTENDS Naturals, Sequences, FiniteSets

CONSTANTS Threads, MaxGen, MaxHeld, MaxOps, Mutation

VARIABLES gen, live, inPool, count, held, stale, pinning, ops

vars == << gen, live, inPool, count, held, stale, pinning, ops >>

Init ==
    /\ gen = 0
    /\ live = FALSE
    /\ inPool = FALSE
    /\ count = 0
    /\ held = [ t \in Threads |-> << >> ]
    /\ stale = [ t \in Threads |-> FALSE ]
    /\ pinning = [ t \in Threads |-> 0 ]
    /\ ops = [ t \in Threads |-> 0 ]

Views == UNION { { << t, i >> : i \in DOMAIN held[t] } : t \in Threads }

Alloc(t) ==
    /\ ops[t] < MaxOps /\ ~live /\ gen < MaxGen
    /\ Len(held[t]) < MaxHeld /\ pinning[t] = 0 /\ ~stale[t]
    /\ gen' = gen + 1
    /\ live' = TRUE
    /\ inPool' = TRUE
    /\ ops' = [ ops EXCEPT ![t] = ops[t] + 1 ]
    /\ IF Mutation = "m1"
       THEN /\ pinning' = [ pinning EXCEPT ![t] = gen + 1 ]
            /\ UNCHANGED << count, held >>
       ELSE /\ count' = 1
            /\ held' = [ held EXCEPT ![t] = Append(held[t], gen + 1) ]
            /\ UNCHANGED pinning
    /\ UNCHANGED stale

\* m1 only: makeView after the unlock
Pin(t) ==
    /\ pinning[t] # 0
    /\ count' = count + 1
    /\ held' = [ held EXCEPT ![t] = Append(held[t], pinning[t]) ]
    /\ pinning' = [ pinning EXCEPT ![t] = 0 ]
    /\ UNCHANGED << gen, live, inPool, stale, ops >>

Derive(t) ==
    /\ ops[t] < MaxOps /\ Len(held[t]) < MaxHeld /\ pinning[t] = 0 /\ ~stale[t]
    /\ \E v \in Views :
        /\ count' = count + 1
        /\ held' = [ held EXCEPT ![t] = Append(held[t], held[v[1]][v[2]]) ]
    /\ ops' = [ ops EXCEPT ![t] = ops[t] + 1 ]
    /\ UNCHANGED << gen, live, inPool, stale, pinning >>

Drop(t) ==
    /\ held[t] # << >> /\ ~stale[t]
    /\ count' = count - 1
    /\ held' = [ held EXCEPT ![t] = Tail(held[t]) ]
    /\ stale' = [ stale EXCEPT ![t] = TRUE ]
    /\ UNCHANGED << gen, live, inPool, pinning, ops >>

Release(t) ==
    /\ stale[t]
    /\ IF inPool /\ (count = 0 \/ Mutation = "m2")
       THEN /\ inPool' = FALSE
            /\ live' = FALSE
       ELSE UNCHANGED << inPool, live >>
    /\ stale' = [ stale EXCEPT ![t] = FALSE ]
    /\ UNCHANGED << gen, count, held, pinning, ops >>

Idle(t) == held[t] = << >> /\ ~stale[t] /\ pinning[t] = 0

Terminated ==
    /\ \A t \in Threads : Idle(t) /\ (ops[t] = MaxOps \/ live \/ gen = MaxGen)
    /\ UNCHANGED vars

Next ==
    \/ Terminated
    \/ \E t \in Threads : Alloc(t) \/ Pin(t) \/ Derive(t) \/ Drop(t) \/ Release(t)

Spec == Init /\ [][Next]_vars /\ WF_vars(Next)

\* every held or pinning view points at the object living at the address
NoUseAfterFree ==
    /\ \A v \in Views : held[v[1]][v[2]] = gen /\ live
    /\ \A t \in Threads : pinning[t] # 0 => pinning[t] = gen /\ live

\* the counter equals the views of the live object
CountConsistent == live => count = Cardinality({ v \in Views : held[v[1]][v[2]] = gen })

\* an atlas whose last view died is freed: the last dropper's release sees 0
NoLeak == (live /\ count = 0 /\ \A t \in Threads : pinning[t] = 0) ~> ~live

=============================================================================
