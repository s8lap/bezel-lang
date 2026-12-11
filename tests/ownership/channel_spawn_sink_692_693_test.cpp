// Spec-derived ownership tests for issues #692 and #693.
//
// #692 — §6.9 / §30.15: ChannelSender<T>.Send ownership carve-out for
// value-typed / string T.
//
//   §30.15 (stdlib §6.9): "For sendable value-typed T and string, the
//   ownership modifiers drop out: Send(item: T)."  The channel slot is a
//   copy — there is no heap object to transfer and the owned-sink rule must
//   NOT fire. builtinOwnedSinkArg was unconditionally marking Send argPos 0
//   as an owned sink regardless of T, causing a false "borrow cannot be
//   passed where owned is required" error for int/bool/string/enum locals.
//
// #693 — §30.14: Domain.Spawn sinks ALL entry arguments (argPos >= 1).
//
//   §30.14 (v0.361), Bezel_Language_Spec.md:10126: "Data enters the new
//   domain only through the explicit `arg` parameters, which must be of
//   sendable types; class-typed arguments are `owned` and are moved through
//   the spawn into the entry's parameter."  builtinOwnedSinkArg had
//   `argPos == 1`, so only the first extra arg was an owned sink. A
//   second owned arg (e.g. ch.NewSender() at pos 2) was falsely rejected
//   with "borrow cannot be passed where owned is required".
//
// #10241 (stdlib §6.8, v0.361) — the rows stdlib §6.8 declares take the
// entry plus AT MOST ONE `arg`, so a call with TWO spawn arguments binds NO
// row and is refused at the call site ("Domain.Spawn takes at most one
// `arg`").  The pos-2 rows below therefore no longer describe an admitted
// program: each was flipped to pin the refusal, and the OWNED-SINK subject
// they carried is now moot for pos 2 (pos 1 — the only `arg` a row binds —
// is still pinned by `spawn_one_owned_arg_pos1_accepted_30_14` and
// `spawn_borrow_at_pos1_rejected_30_14`).  The flipped rows are named in
// the fix's commit body.
//
// #10424 (stdlib §6.8, §30.14, v0.361) — the owned-sink rule itself is
// narrowed: `builtinOwnedSinkArg` covered EVERY extra argument
// (`argPos >= 1`, the #693 fix), but stdlib §6.8 binds at most ONE `arg`
// and sema refuses a spawn that passes more (#10241) — so the only
// owned-sink position a spawn can have is `argPos == 1`.  The three
// remaining pos-2 borrow rows are flipped to pin the §6.8 refusal AND to
// pin that a borrow at pos 2 is no longer an owned-sink violation (they
// are RED without the fix).  The pos-1 rows are untouched: pos 1 is still
// an owned sink.

#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::hasErrorMessage;
using bezel::test::parseAndCheckOwnership;

// ---------------------------------------------------------------------------
// #692 — ChannelSender<int>.Send carve-out (§6.9 / §30.15)
// ---------------------------------------------------------------------------

// §30.15: Send(item: int) — value-typed T → ownership modifiers drop out.
// Passing a plain local `n: int` must be accepted (no owned sink, no borrow
// rejection). This is the exact repro from issue #692.
BEZEL_TEST(channel_spawn_sink_692_693,
           channel_send_int_local_accepted_6_9_30_15) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class W "
        "  public static method P(owned tx: ChannelSender<int>) "
        "    using var s := move tx; "
        "    var n := 41; "
        "    s.Send(n); "
        "    s.Send(42); "
        "  end P; "
        "end W;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// §30.15: Send(item: bool) — bool is also value-typed; same carve-out.
BEZEL_TEST(channel_spawn_sink_692_693,
           channel_send_bool_local_accepted_6_9_30_15) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class W "
        "  public static method P(owned tx: ChannelSender<bool>) "
        "    using var s := move tx; "
        "    var flag := true; "
        "    s.Send(flag); "
        "  end P; "
        "end W;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// §30.15: Send(item: string) — string is runtime-managed, also drops out.
BEZEL_TEST(channel_spawn_sink_692_693,
           channel_send_string_local_accepted_6_9_30_15) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class W "
        "  public static method P(owned tx: ChannelSender<string>) "
        "    using var s := move tx; "
        "    var msg := \"hello\"; "
        "    s.Send(msg); "
        "  end P; "
        "end W;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// §30.15 NEGATIVE: ChannelSender<T> with class-typed T — owned sink DOES apply.
// A borrow of a class-typed local must be rejected at Send (the channel takes
// ownership of the heap object). This pins the negative boundary so the
// carve-out is not over-applied to class channels.
BEZEL_TEST(channel_spawn_sink_692_693,
           channel_send_class_borrow_rejected_6_9_30_15) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Report end Report; "
        "class W "
        "  public static method P(b: Report, owned tx: ChannelSender<Report>) "
        "    using var s := move tx; "
        "    s.Send(b); "  // b is a borrow → must be rejected
        "  end P; "
        "end W;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(
        r, "a borrow cannot be passed where an `owned` value is required"));
}

// §30.15 POSITIVE boundary: ChannelSender<T> with class-typed T and a `new`
// expression (an owned value) must still be accepted.
//
// `Report` is `sealed` so the element type argument is SENDABLE: §30.14 makes
// a class type sendable iff it is transfer-closed (`sealed`), so an unsealed
// `Report` is now rejected at the `ChannelSender<Report>` type argument with
// §14.2's `does not satisfy the constraint where T: sendable` — a DIFFERENT
// rule from the one this row pins. Sealing leaves the row's subject intact:
// T is still a class type, `new Report()` is still an owned value, and the
// boundary still tested is owned-vs-borrow at the `Send` call site.
BEZEL_TEST(channel_spawn_sink_692_693,
           channel_send_class_new_expr_accepted_6_9_30_15) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "sealed class Report end Report; "
        "class W "
        "  public static method P(owned tx: ChannelSender<Report>) "
        "    using var s := move tx; "
        "    s.Send(new Report()); "  // new → owned value → accepted
        "  end P; "
        "end W;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// ---------------------------------------------------------------------------
// #693 — Domain.Spawn sinks ALL entry args (argPos >= 1), per §30.14
// ---------------------------------------------------------------------------

// #693's headline case, FLIPPED by #10241 (stdlib §6.8, v0.361): the rows
// stdlib §6.8 declares take the entry plus AT MOST ONE `arg`, so
// `Domain.Spawn(Worker.Run, ch1.NewSender(), ch2.NewSender())` binds NO row
// and is refused at the call site — the pos-2 owned sink the row used to
// pin is no longer an admitted program.
//
// Shape: Worker.Run(owned tx1: ChannelSender<int>, owned tx2: ChannelSender<int>)
// Domain.Spawn(Worker.Run, ch1.NewSender(), ch2.NewSender())
//   → refused: "Domain.Spawn takes at most one `arg`" (stdlib §6.8)
BEZEL_TEST(channel_spawn_sink_692_693,
           spawn_two_owned_args_refused_stdlib_6_8) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Worker "
        "  public static method Run("
        "      owned tx1: ChannelSender<int>, "
        "      owned tx2: ChannelSender<int>) "
        "    using var s1 := move tx1; "
        "    using var s2 := move tx2; "
        "    s1.Send(1); "
        "    s2.Send(2); "
        "  end Run; "
        "end Worker; "
        "class Program "
        "  public static async method Main(): Task<int> "
        "    using var ch1 := new Channel<int>(); "
        "    using var ch2 := new Channel<int>(); "
        "    using var w := Domain.Spawn(Worker.Run, ch1.NewSender(), ch2.NewSender()); "
        "    await w; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(
        r, "Domain.Spawn takes at most one `arg`"));
}

// §30.14: pos 1 alone still accepted (regression guard for the original
// behaviour that already worked before #693 fix).
BEZEL_TEST(channel_spawn_sink_692_693,
           spawn_one_owned_arg_pos1_accepted_30_14) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Worker "
        "  public static method Run(owned tx: ChannelSender<int>) "
        "    using var s := move tx; "
        "    s.Send(1); "
        "  end Run; "
        "end Worker; "
        "class Program "
        "  public static async method Main(): Task<int> "
        "    using var ch := new Channel<int>(); "
        "    using var w := Domain.Spawn(Worker.Run, ch.NewSender()); "
        "    await w; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// §30.14 NEGATIVE: a borrow at a Spawn arg position (pos 1) must still be
// rejected. The owned-sink rule does not permit passing a bare borrow.
BEZEL_TEST(channel_spawn_sink_692_693,
           spawn_borrow_at_pos1_rejected_30_14) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Worker "
        "  public static method Run(owned tx: ChannelSender<int>) "
        "    using var s := move tx; "
        "  end Run; "
        "end Worker; "
        "class Program "
        "  public static async method Main(b: ChannelSender<int>): Task<int> "
        "    using var w := Domain.Spawn(Worker.Run, b); "  // b is a borrow → rejected
        "    await w; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(
        r, "a borrow cannot be passed where an `owned` value is required"));
}

// #10424 (stdlib §6.8, §30.14, v0.361), FLIPPED from
// `spawn_borrow_at_pos2_rejected_30_14`: a spawn binds the entry plus AT MOST
// ONE `arg`, so a borrow at pos 2 is not a reachable owned-sink position any
// more — the owned-sink rule covers argPos == 1 only. The call binds NO
// stdlib §6.8 row and is refused at the call site.
//
// Shape: Worker.Run(owned tx: ChannelSender<int>, owned tx2: ChannelSender<int>)
// Domain.Spawn(Worker.Run, move sender1, b2)
//   → refused: "Domain.Spawn takes at most one `arg`" (stdlib §6.8)
BEZEL_TEST(channel_spawn_sink_692_693,
           spawn_borrow_at_pos2_refused_stdlib_6_8) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Worker "
        "  public static method Run("
        "      owned tx: ChannelSender<int>, "
        "      owned tx2: ChannelSender<int>) "
        "    using var s := move tx; "
        "    using var s2 := move tx2; "
        "  end Run; "
        "end Worker; "
        "class Program "
        "  public static async method Main("
        "      owned sender1: ChannelSender<int>, "
        "      b2: ChannelSender<int>): Task<int> "
        "    using var w := Domain.Spawn(Worker.Run, move sender1, b2); "
        "    await w; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(
        r, "Domain.Spawn takes at most one `arg`"));
    // #10424: pos 2 is no longer an owned-sink position, so the borrow at
    // pos 2 is NOT diagnosed as an owned-sink violation — the §6.8 refusal
    // is the whole verdict.
    BEZEL_EXPECT_FALSE(hasErrorMessage(
        r, "a borrow cannot be passed where an `owned` value is required"));
}

// #693 residual, FLIPPED by #10241 (stdlib §6.8, v0.361): the rows stdlib
// §6.8 declares take the entry plus AT MOST ONE `arg`, so a call with a
// `move` at pos 1 AND an owned-producing call at pos 2 binds NO row and is
// refused at the call site.
//
// Shape: Worker.Run(owned tx1: ChannelSender<int>, owned tx2: ChannelSender<int>)
// Domain.Spawn(Worker.Run, move sender1, ch2.NewSender())
//   → refused: "Domain.Spawn takes at most one `arg`" (stdlib §6.8)
BEZEL_TEST(channel_spawn_sink_692_693,
           spawn_move_at_pos1_then_owned_call_at_pos2_refused_stdlib_6_8) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Worker "
        "  public static method Run("
        "      owned tx1: ChannelSender<int>, "
        "      owned tx2: ChannelSender<int>) "
        "    using var s1 := move tx1; "
        "    using var s2 := move tx2; "
        "    s1.Send(1); "
        "    s2.Send(2); "
        "  end Run; "
        "end Worker; "
        "class Program "
        "  public static async method Main("
        "      owned sender1: ChannelSender<int>): Task<int> "
        "    using var ch2 := new Channel<int>(); "
        "    using var w := Domain.Spawn(Worker.Run, move sender1, ch2.NewSender()); "
        "    await w; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(
        r, "Domain.Spawn takes at most one `arg`"));
}

// #10424 (stdlib §6.8, §30.14, v0.361), FLIPPED from
// `spawn_move_at_pos1_then_borrow_at_pos2_rejected_30_14`: the move at pos 1
// is still an owned transfer, but pos 2 is no longer an owned-sink position
// (the rule covers argPos == 1 only), and the call binds NO stdlib §6.8 row
// — so it is refused at the call site.
//
// Shape: Worker.Run(owned tx1: ChannelSender<int>, owned tx2: ChannelSender<int>)
// Domain.Spawn(Worker.Run, move sender1, b2)
//   → refused: "Domain.Spawn takes at most one `arg`" (stdlib §6.8)
BEZEL_TEST(channel_spawn_sink_692_693,
           spawn_move_at_pos1_then_borrow_at_pos2_refused_stdlib_6_8) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Worker "
        "  public static method Run("
        "      owned tx1: ChannelSender<int>, "
        "      owned tx2: ChannelSender<int>) "
        "    using var s1 := move tx1; "
        "    using var s2 := move tx2; "
        "  end Run; "
        "end Worker; "
        "class Program "
        "  public static async method Main("
        "      owned sender1: ChannelSender<int>, "
        "      b2: ChannelSender<int>): Task<int> "  // b2 is a borrow
        "    using var w := Domain.Spawn(Worker.Run, move sender1, b2); "
        "    await w; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(
        r, "Domain.Spawn takes at most one `arg`"));
    // #10424: pos 2 is no longer an owned-sink position, so the borrow there
    // is NOT diagnosed as an owned-sink violation.
    BEZEL_EXPECT_FALSE(hasErrorMessage(
        r, "a borrow cannot be passed where an `owned` value is required"));
}

// ---------------------------------------------------------------------------
// #693 residual — move-of-Clone-bound-local at pos 1 (§30.14 / §28.13)
// ---------------------------------------------------------------------------
// The root cause of the residual: `var clone := sm.Clone()` was classified
// Borrowed because producerState did not recognise Shared<T>.Clone() (a
// builtin owned-returning call with no MethodDecl) as an owned producer.
// When the local entered Domain.Spawn as `move clone`, ownedArgSourceIsBorrow
// found state==Borrowed and falsely fired the owned-sink diagnostic.

// #693 residual, FLIPPED by #10241 (stdlib §6.8, v0.361): the rows stdlib
// §6.8 declares take the entry plus AT MOST ONE `arg`, so
// Domain.Spawn(entry, move clone, ch.NewSender()) binds NO row and is
// refused at the call site.
//
// Shape: Domain.Spawn(Worker.Run, move clone, ch.NewSender())
//   → refused: "Domain.Spawn takes at most one `arg`" (stdlib §6.8)
BEZEL_TEST(channel_spawn_sink_692_693,
           spawn_move_of_clone_bound_local_pos1_then_new_sender_pos2_refused_stdlib_6_8) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Worker "
        "  public static method Run("
        "      owned sm: Shared<Mutex>, "
        "      owned tx: ChannelSender<int>) "
        "    using var s := move sm; "
        "    using var sender := move tx; "
        "    sender.Send(1); "
        "  end Run; "
        "end Worker; "
        "class Program "
        "  public static async method Main(): Task<int> "
        "    using var ch := new Channel<int>(); "
        "    using var sm := new Shared<Mutex>(new Mutex()); "
        "    var clone := sm.Clone(); "
        "    using var w := Domain.Spawn(Worker.Run, move clone, ch.NewSender()); "
        "    await w; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(
        r, "Domain.Spawn takes at most one `arg`"));
}

// #693 residual, FLIPPED by #10241 (stdlib §6.8, v0.361): the rows stdlib
// §6.8 declares take the entry plus AT MOST ONE `arg`, so a spawn with two
// clone-bound locals binds NO row and is refused at the call site.
BEZEL_TEST(channel_spawn_sink_692_693,
           spawn_move_of_clone_pos1_clone_at_pos2_refused_stdlib_6_8) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Worker "
        "  public static method Run("
        "      owned sm1: Shared<Mutex>, "
        "      owned sm2: Shared<Mutex>) "
        "    using var s1 := move sm1; "
        "    using var s2 := move sm2; "
        "  end Run; "
        "end Worker; "
        "class Program "
        "  public static async method Main(): Task<int> "
        "    using var sm := new Shared<Mutex>(new Mutex()); "
        "    var c1 := sm.Clone(); "
        "    var c2 := sm.Clone(); "
        "    using var w := Domain.Spawn(Worker.Run, move c1, move c2); "
        "    await w; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(
        r, "Domain.Spawn takes at most one `arg`"));
}

// #10424 (stdlib §6.8, §30.14, v0.361), FLIPPED from
// `spawn_move_of_clone_pos1_borrow_at_pos2_rejected_30_14`: pos 2 is no
// longer an owned-sink position (the rule covers argPos == 1 only) and the
// call binds NO stdlib §6.8 row — so it is refused at the call site.
//
// Shape: Domain.Spawn(Worker.Run, move clone, b)
//   → refused: "Domain.Spawn takes at most one `arg`" (stdlib §6.8)
BEZEL_TEST(channel_spawn_sink_692_693,
           spawn_move_of_clone_pos1_borrow_at_pos2_refused_stdlib_6_8) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Worker "
        "  public static method Run("
        "      owned sm: Shared<Mutex>, "
        "      owned tx: ChannelSender<int>) "
        "    using var s := move sm; "
        "    using var sender := move tx; "
        "  end Run; "
        "end Worker; "
        "class Program "
        "  public static async method Main("
        "      b: ChannelSender<int>): Task<int> "
        "    using var sm := new Shared<Mutex>(new Mutex()); "
        "    var clone := sm.Clone(); "
        "    using var w := Domain.Spawn(Worker.Run, move clone, b); "
        "    await w; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(
        r, "Domain.Spawn takes at most one `arg`"));
    // #10424: pos 2 is no longer an owned-sink position, so the borrow there
    // is NOT diagnosed as an owned-sink violation.
    BEZEL_EXPECT_FALSE(hasErrorMessage(
        r, "a borrow cannot be passed where an `owned` value is required"));
}

// §30.14 / §28.3 NEGATIVE: re-moving a moved-from clone after Spawn must be
// rejected. Confirms the move is recorded and use-after-move is diagnosed.
// Uses `var c2 := move clone` after the spawn — the `move` form always goes
// through checkRead, which catches the moved-from state (§28.3).
BEZEL_TEST(channel_spawn_sink_692_693,
           spawn_remov_of_clone_after_spawn_rejected_28_3) {
    auto r = parseAndCheckOwnership(
        "module M; "
        "class Worker "
        "  public static method Run(owned sm: Shared<Mutex>) "
        "    using var s := move sm; "
        "  end Run; "
        "end Worker; "
        "class Program "
        "  public static async method Main(): Task<int> "
        "    using var sm := new Shared<Mutex>(new Mutex()); "
        "    var clone := sm.Clone(); "
        "    using var w := Domain.Spawn(Worker.Run, move clone); "
        "    var c2 := move clone; "  // clone moved → use-after-move → error
        "    await w; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(
        r, "already moved out"));
}

