# Slice 1 · Event delivery and recording

Accepted 2026-12-21 · [D061–D065](../decisions/market-scope.md) · [Event payloads](exchange.md) · [Frozen acceptance scenarios](first-slice-acceptance.md)

The exchange selects recipients and creates the payloads. A concrete `Exchange` borrows an `EventPublisher`, which forwards each call synchronously to a recording sink. The recorder owns the copies inspected by the fixture.

```mermaid
flowchart TD
    E["Exchange"] -->|"Recipient and private event"| P["EventPublisher"]
    E -->|"Public event"| P
    P -->|"Synchronous borrow"| R["RecordingEventSink"]
    R --> A["Directed private records"]
    R --> B["Public records"]
```

## Recording sink

```cpp
struct DirectedPrivateEvent {
    ParticipantId recipient;
    PrivateEvent event;
};

class RecordingEventSink {
public:
    void publishPrivate(ParticipantId recipient, const PrivateEvent& event);
    void publishPublic(const PublicEvent& event);

    [[nodiscard]] auto privateEventsFor(ParticipantId participant) const
    {
        return private_events_
            | std::views::filter([participant](const auto& entry) {
                return entry.recipient == participant;
            })
            | std::views::transform([](const auto& entry) -> const PrivateEvent& {
                return entry.event;
            });
    }

    [[nodiscard]] std::span<const PublicEvent> publicEvents() const noexcept;
    void clear() noexcept;

private:
    std::vector<DirectedPrivateEvent> private_events_;
    std::vector<PublicEvent> public_events_;
};
```

- Append one owning entry per publication. Preserve insertion order within each vector. No ordering between private and public streams is promised.
- The trusted fixture queries a participant's records through a lazy, read-only view. A complete traversal scans O(N) private entries without allocating a filtered collection. Keep the view alive while using its iterators. The public span is a constant-time borrow.
- Finish all observations before the next write, reset or recorder destruction. Copy any values needed across those boundaries. Never retain views, iterators, spans or element references across them.
- Use an independent fixture per frozen scenario. After seeding S1 and its route, call `clear()` to discard startup outputs while retaining vector capacity. This resets only captured records. Book state, routes and identity sequences are unaffected.

## Publisher and ownership

```cpp
template<typename T>
concept EventSink = requires(
    T& sink, ParticipantId recipient,
    const PrivateEvent& private_event, const PublicEvent& public_event
) {
    { sink.publishPrivate(recipient, private_event) } -> std::same_as<void>;
    { sink.publishPublic(public_event) } -> std::same_as<void>;
};

template<EventSink Sink>
class BasicEventPublisher {
public:
    explicit BasicEventPublisher(Sink& sink);

    void publishPrivate(ParticipantId recipient, const PrivateEvent& event);
    void publishPublic(const PublicEvent& event);

private:
    Sink& sink_;
};

using EventPublisher = BasicEventPublisher<RecordingEventSink>;
```

The concept checks callable expressions and return types. The lifetime and routing guarantees require separate review. The alias selects one concrete publisher at build time. Changing the selection requires recompiling its users.

The fixture owns the objects. Construct the recorder first, the publisher second and the exchange last. They are destroyed in reverse order. No referenced dependency may be destroyed or moved away while in use.

```cpp
RecordingEventSink recorder;
EventPublisher publisher{recorder};
Exchange exchange{publisher};
```

Each event is borrowed through `const&` only for the duration of its publication call. The recorder must copy the payload before returning. It retains no reference into the exchange, the reusable match result or a temporary variant.

## Failure and reentrancy

Guard the entire `Exchange::newOrder` call with a per-exchange RAII guard, from entry through validation and all delivery paths, including private rejection. An attempted nested submission on the same exchange is an invariant violation. Stop before it can touch IDs, routing, book state or the reusable result. One processing thread owns this state. The guard provides no cross-thread synchronization.

If a sink fails, stop the simulation and do not accept another command or translate the failure into a business rejection. Already delivered events can remain visible. For example, both fills may have been recorded before the public trade failed. The failed run provides no rollback or atomic delivery guarantee. See [deferred recovery work](../decisions/deferred.md).
