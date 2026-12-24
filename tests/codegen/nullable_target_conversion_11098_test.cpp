// §5.1 "Nullable conversions" (v0.369) at every store whose target type is
// declared elsewhere: "`S?` implicitly converts to `T?` whenever `S` implicitly
// converts to `T`" and "`S` converts to `T?` via `S → T → T?`".
//
// All of them go through `Emitter::convertToDeclaredType`, which reads the
// source by its expression and the target by its declared type. Before it, each
// store had its own part of the rule, on the LLVM types only: an unsigned source
// was sign-extended, and an `S?` was wrapped a second time or stored as it was.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

void expectPrints(const std::string& src, const std::string& expected) {
    auto r = runAot(src);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

}  // namespace

// §5.1: "`S?` implicitly converts to `T?` whenever `S` implicitly converts to
// `T`", at every store into an array-backed element. The `int?` pair was
// wrapped a second time (an internal error).
BEZEL_TEST(nullable_target_11093, lifted_element_of_an_array_backed_collection_spec_5_1) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        " "
        "public class P "
        "public static method Main(): int "
        "var i: int? := -2000000000; var n: int? := null; var u: uint? := 4000000000u; "
        "var a: Array<long?> := [i, n, u]; "
        "a.Add(i); a.Add(n); a.Insert(0, u); "
        "Console.WriteLine($\"{a[0]!} {a[1]!} {a[2] is null} {a[3]!} {a[4]!} {a[5] is null}\"); "
        "var q := new Queue<double?>(); q.Enqueue(u); "
        "var s := new Stack<decimal?>(); s.Push(i); "
        "var f := new Array<long?>(2, i); "
        "Console.WriteLine($\"{q.Dequeue()!} {s.Pop()!} {f[1]!}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "4000000000 -2000000000 True 4000000000 -2000000000 True\n4e+09 -2000000000 -2000000000\n");
}

// §5.1 at the element of a `Set` and of a `LinkedList`: neither store converted
// (an internal error for a variable).
BEZEL_TEST(nullable_target_11093, number_added_to_a_set_or_a_linked_list_spec_5_1) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        " "
        "public class P "
        "public static method Main(): int "
        "var b: byte := 200; var i: int? := -2000000000; "
        "var s := new Set<int?>(); s.Add(b); "
        "var t := new Set<long?>(); Console.WriteLine($\"{t.TryAdd(i)} {t.TryAdd(i)}\"); "
        "var l := new LinkedList<long?>(); l.AddLast(i); l.AddFirst(b); "
        "Console.WriteLine($\"{s.ToArray()[0]!} {t.ToArray()[0]!} {l.First!} {l.Last!}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "True False\n200 -2000000000 200 -2000000000\n");
}

// §5.1 at `Fill` and at the index write of an `ArraySpan<T?>`: the bare payload
// was stored over the tagged slot (read back as `null` or `0`).
BEZEL_TEST(nullable_target_11093, element_written_through_a_span_spec_5_1) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        " "
        "public class P "
        "public static method Main(): int "
        "var i: int? := -2000000000; var u: uint := 4000000000u; "
        "var a: Array<long?> := [null, null, null]; "
        "var s := a.AsSpan(); s.Fill(i); s[1] := u; s[2] := null; "
        "Console.WriteLine($\"{a[0] ?? 1L} {a[1] ?? 1L} {a[2] is null}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "-2000000000 4000000000 True\n");
}

// §5.1 / §15.4: an `int?` element of a `[2]long?` literal, as a local, a
// returned value, an argument, a record component and a field initializer.
// #10621's comment has the local form (garbage).
BEZEL_TEST(nullable_target_10621, lifted_element_of_an_inline_array_literal_spec_15_4) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        "public record R(A: [2]long?); "
        "public class K(p: int?) "
        "public A: [2]long? := [p, null]; "
        "end K; "
        "public class H "
        "public static method Ret(p: int?): [2]long? "
        "return [p, null]; "
        "end Ret; "
        "public static method Arg(p: [2]long?): long? => p[0]; "
        "end H; "
        "public class P "
        "public static method Main(): int "
        "var v: int? := -2000000000; "
        "var a: [2]long? := [v, null]; var k := new K(v); var r := new R([v, null]); "
        "Console.WriteLine($\"{a[0] ?? 1L} {H.Ret(v)[0] ?? 1L} {H.Arg([v, null]) ?? 1L} {r.A[0] ?? 1L} {k.A[0] ?? 1L} {a[1] is null}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "-2000000000 -2000000000 -2000000000 -2000000000 -2000000000 True\n");
}

// §15.4 / §5.1: the elements of a literal sent to a `Channel<[2]T?>` are
// converted to `T?`. They were stored bare and arrived as zeros.
BEZEL_TEST(nullable_target_11086, inline_array_literal_sent_to_a_channel_spec_15_4) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        "public record S(V: string); "
        "public class P "
        "public static async method Main(): Task<int> "
        "using var ch := new Channel<[2]int?>(); using var tx := ch.NewSender(); "
        "tx.Send([7, -8]); await tx.SendAsync([null, 9]); "
        "var v := await ch.Receive(); var w := await ch.Receive(); "
        "Console.WriteLine($\"{v[0] ?? 1} {v[1] ?? 1} {w[0] is null} {w[1] ?? 1}\"); "
        "using var cs := new Channel<[2]S?>(); using var ts := cs.NewSender(); "
        "ts.Send([new S(\"a\" + 1.ToString()), null]); "
        "var x := await cs.Receive(); "
        "Console.WriteLine($\"{x[0]!.V} {x[1] is null}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "7 -8 True 9\na1 True\n");
}

// §5.1: "`S` converts to `T?` via `S → T → T?`" at the value argument of `Add`
// and `TryAdd`. A literal was stored unconverted and a variable was an internal
// error.
BEZEL_TEST(nullable_target_11098, dictionary_add_and_try_add_spec_5_1) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        " "
        "public class P "
        "public static method Main(): int "
        "var b: byte := 200; var i: int? := -2000000000; "
        "var d := new Dictionary<int, double?>(); "
        "d.Add(1, 42); d.Add(2, i); d.TryAdd(3, b); d.TryAdd(4, null); "
        "Console.WriteLine($\"{d[1]!} {d[2]!} {d[3]!} {d[4] is null}\"); "
        "var s := new SortedDictionary<int, long?>(); "
        "s.Add(1, b); s.Add(2, i); "
        "Console.WriteLine($\"{s[1]!} {s[2]!}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "42 -2e+09 200 True\n200 -2000000000\n");
}

// §5.1 at `Send(owned item: T)` and `SendAsync` with `T` = `long?`: an `int?`
// was stored in a cell of its own size (the receiver read past it), and an
// unsigned argument was sign-extended.
BEZEL_TEST(nullable_target_10924, number_sent_to_a_channel_of_a_nullable_item_spec_30_15) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        " "
        "public class P "
        "public static async method Main(): Task<int> "
        "using var ch := new Channel<long?>(); using var tx := ch.NewSender(); "
        "var i: int? := -2000000000; var n: int? := null; var b: byte := 200; var u: uint := 4000000000u; "
        "tx.Send(i); tx.Send(n); tx.Send(b); await tx.SendAsync(u); "
        "var p := await ch.Receive(); var q := await ch.Receive(); "
        "var r := await ch.Receive(); var s := await ch.Receive(); "
        "Console.WriteLine($\"{p ?? 1L} {q is null} {r ?? 1L} {s ?? 1L}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "-2000000000 True 200 4000000000\n");
}

// §5.1 at `Send(owned item: T)` with a `T` that is not nullable: the
// argument's own bits went into the cell.
BEZEL_TEST(nullable_target_11013, number_sent_to_a_channel_of_a_wider_number_spec_30_15) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        " "
        "public class P "
        "public static async method Main(): Task<int> "
        "using var cl := new Channel<long>(); using var tl := cl.NewSender(); "
        "using var cd := new Channel<double>(); using var td := cd.NewSender(); "
        "using var cm := new Channel<decimal>(); using var tm := cm.NewSender(); "
        "var i: int := -3; tl.Send(i); td.Send(i); tm.Send(3); "
        "var l := await cl.Receive(); var d := await cd.Receive(); var m := await cm.Receive(); "
        "Console.WriteLine($\"{l} {d} {m}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "-3 -3 3\n");
}

// §5.1 at a record component: the lifted `int?` argument of `new`, and the
// replacement of `with`, which did not convert at all.
BEZEL_TEST(nullable_target_conversion, record_component_of_a_constructor_and_of_with_spec_9_5) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        "public record R(A: long?, B: long); "
        "public class P "
        "public static method Main(): int "
        "var i: int? := -2000000000; var u: uint := 4000000000u; "
        "var a := new R(i, 1L); var b := a with(A := u, B := u); var c := b with(A := i); var d := b with(A := null); "
        "Console.WriteLine($\"{a.A ?? 1L} {b.A ?? 1L} {b.B} {c.A ?? 1L} {d.A is null}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "-2000000000 4000000000 4000000000 -2000000000 True\n");
}

// §5.1: the lifted `S? → T?` of a `return` and of an argument: an unsigned
// source was sign-extended, and `decimal?` was an internal error.
BEZEL_TEST(nullable_target_conversion, returned_and_passed_lifted_value_spec_5_1) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        "public class H "
        "public static method F(p: uint?): long? "
        "return p; "
        "end F; "
        "public static method G(p: decimal?): decimal? => p; "
        "end H; "
        "public class P "
        "public static method Main(): int "
        "var u: uint? := 4000000000u; var i: int? := -2000000000; "
        "Console.WriteLine($\"{H.F(u) ?? 1L} {H.F(null) is null} {H.G(i) ?? 1m}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "4000000000 True -2000000000\n");
}

// §5.1 / §23.4: the value written through an indexer: the signedness was the
// indexer's, not the value's, and an `S?` was an internal error.
BEZEL_TEST(nullable_target_conversion, user_indexer_setter_spec_23_4) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        "public interface IK "
        "property [i: int]: long?; "
        "end IK; "
        "public class K: IK "
        "private a: Array<long?> := [null]; "
        "public property [i: int]: long? "
        "get => a[i]; "
        "set => do a[i] := value; end; "
        "end; "
        "end K; "
        "public class P "
        "public static method Main(): int "
        "var k := new K(); var o: IK := k; var u: uint := 4000000000u; var i: int? := -2000000000; "
        "o[0] := u; Console.WriteLine(o[0] ?? 1L); "
        "o[0] := i; Console.WriteLine(o[0] ?? 1L); "
        "return 0; "
        "end Main; "
        "end P; ",
        "4000000000\n-2000000000\n");
}

// §5.1 / §23.3: a block-bodied setter is inlined, and its `value` had the type
// of the assigned expression: an unsigned one was sign-extended.
BEZEL_TEST(nullable_target_conversion, value_of_a_block_bodied_setter_spec_23_3) {
    expectPrints(
        "module M; "
        "import System; "
        "public class K "
        "private _b: decimal? := null; "
        "private static _s: long? := null; "
        "private _n: long := 0; "
        "public property B: decimal? "
        "get => _b; "
        "set => do _b := value; end; "
        "end B; "
        "public static property S: long? "
        "get => _s; "
        "set => do _s := value; end; "
        "end S; "
        "public property N: long "
        "get => _n; "
        "set => do _n := value; end; "
        "end N; "
        "end K; "
        "public class G<T> "
        "private _b: T? := null; "
        "public property B: T? "
        "get => _b; "
        "set => do _b := value; end; "
        "end B; "
        "end G; "
        "public class P "
        "public static method Main(): int "
        "var u: uint? := 4000000000u; var b: byte := 200; var z: uint? := null; "
        "var k := new K(); var g := new G<decimal>(); "
        "k.B := u; K.S := u; k.N := 4000000000u; g.B := u; "
        "Console.WriteLine($\"{k.B ?? 1m} {K.S ?? 1L} {k.N} {g.B ?? 1m}\"); "
        "k.B := b; K.S := b; k.N := b; g.B := b; "
        "Console.WriteLine($\"{k.B ?? 1m} {K.S ?? 1L} {k.N} {g.B ?? 1m}\"); "
        "k.B := z; k.B ??= u; g.B := z; "
        "Console.WriteLine($\"{k.B ?? 1m} {g.B is null}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "4000000000 4000000000 4000000000 4000000000\n"
        "200 200 200 200\n4000000000 True\n");
}

// §5.1 / §14.1: an `S?` argument at a `T?` parameter, where the callee's body is
// compiled for its type arguments. It was sign-extended, or passed as it was.
BEZEL_TEST(nullable_target_conversion, argument_of_a_generic_callee_spec_14_1) {
    expectPrints(
        "module M; "
        "import System; "
        "public interface IB "
        "method I<T>(x: T?): T?; "
        "end IB; "
        "public class B: IB "
        "public static method S<T>(x: T?): T? => x; "
        "public virtual method V<T>(x: T?): T? => null; "
        "public method I<T>(x: T?): T? => x; "
        "end B; "
        "public class D: B "
        "public override method V<U>(x: U?): U? => x; "
        "end D; "
        "public class G<T>(p: T?) "
        "public F: T? := p; "
        "public method M(x: T?): T? => x; "
        "public virtual method V(x: T?): T? => x; "
        "end G; "
        "public class P "
        "public static method Main(): int "
        "var u: uint? := 4000000000u; var i: int? := -2000000000; var z: uint? := null; "
        "var b: B := new D(); var o: IB := b; var g := new G<decimal>(u); "
        "Console.WriteLine($\"{B.S<decimal>(u) ?? 1m} {b.V<decimal>(u) ?? 1m} \" + "
        "$\"{o.I<decimal>(u) ?? 1m} {b.V<long>(u) ?? 1L} {o.I<long>(u) ?? 1L}\"); "
        "Console.WriteLine($\"{g.F ?? 1m} {g.M(u) ?? 1m} {g.V(u) ?? 1m}\"); "
        "Console.WriteLine($\"{b.V<decimal>(i) ?? 1m} {g.V(i) ?? 1m} \" + "
        "$\"{b.V<decimal>(z) is null} {g.V(z) is null}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "4000000000 4000000000 4000000000 4000000000 4000000000\n"
        "4000000000 4000000000 4000000000\n"
        "-2000000000 -2000000000 True True\n");
}

// §5.1 / §25.1 / §25.2: an operand of a user operator that takes a `T?`. A
// compound assignment unwrapped the operand before the call: `null` became 0.
BEZEL_TEST(nullable_target_conversion, operand_of_a_user_operator_spec_25_2) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public record R(X: string) "
        "public static pure method operator +(a: R, b: decimal?): R "
        "=> new R(a.X + (if b is null then \"null\" else $\"{b!}\") + \";\"); "
        "end R; "
        "public class C "
        "public F: R := new R(\"\"); "
        "private _p: R := new R(\"\"); "
        "public property B: R "
        "get => _p; "
        "set => do _p := value; end; "
        "end B; "
        "end C; "
        "public class P "
        "public static method Main(): int "
        "var u: uint? := 4000000000u; var d: decimal? := null; var i: int := -7; "
        "var r := new R(\"\") + u + d + i; Console.WriteLine(r.X); "
        "var l := new R(\"\"); l += u; l += d; l += i; Console.WriteLine(l.X); "
        "var c := new C(); c.F += u; c.F += d; c.B += u; c.B += d; "
        "Console.WriteLine(c.F.X + c.B.X); "
        "var a: Array<R> := [new R(\"\")]; a[0] += u; a[0] += d; "
        "var m := new Dictionary<int, R>(); m[1] := new R(\"\"); m[1] += u; m[1] += d; "
        "Console.WriteLine(a[0].X + m[1].X); "
        "return 0; "
        "end Main; "
        "end P; ",
        "4000000000;null;-7;\n4000000000;null;-7;\n"
        "4000000000;null;4000000000;null;\n4000000000;null;4000000000;null;\n");
}

// §5.1 / §30.11: `SetResult(result: T)` with `T` = `long?`: the argument was
// copied into the task at its own size.
BEZEL_TEST(nullable_target_conversion, task_completion_source_result_spec_30_11) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        " "
        "public class P "
        "public static async method Main(): Task<int> "
        "var t := new TaskCompletionSource<long?>(); var u: uint := 4000000000u; t.SetResult(u); "
        "var r := await t.Task; Console.WriteLine(r ?? 1L); "
        "return 0; "
        "end Main; "
        "end P; ",
        "4000000000\n");
}

// §30.15: `Send` on a `Channel<float>` was an internal error for every value,
// so `float` as the item type and `int` converted to it (§5.1) are both here.
BEZEL_TEST(nullable_target_11013, float_item_of_a_channel_spec_30_15) {
    expectPrints(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "import System.Threading; "
        "import System.Threading.Tasks; "
        " "
        "public class P "
        "public static async method Main(): Task<int> "
        "using var ch := new Channel<float>(); using var tx := ch.NewSender(); "
        "var i: int := -3; tx.Send(-1.5f); tx.Send(i); "
        "var p := await ch.Receive(); var q := await ch.Receive(); "
        "Console.WriteLine($\"{p} {q}\"); "
        "return 0; "
        "end Main; "
        "end P; ",
        "-1.5 -3\n");
}

// §5.1 / §23.3 / §22.5: the setter of an imported property took the property's
// signedness (and an `S?` was an internal error); beside it, an omitted argument
// of an imported `long?` parameter (each kind of default: xmod_constant_text).
BEZEL_TEST(nullable_target_conversion, imported_setter_and_omitted_argument_spec_22_5) {
    auto r = runAotModules(
        {{"OLib",
        "module OLib; "
        "import System; "
        "public class OG "
        "public static method L(p: long? := 7): long? => p; "
        "end OG; "
        "public class OK1 "
        "public V: long?; "
        "public constructor(p: long? := 7) "
        "this.V := p; "
        "end constructor; "
        "end OK1; "
        "public class OR(b: long? := 7) "
        "public B: long? := b; "
        "end OR; "
        "public class OP "
        "public property Q: long? := null; "
        "end OP; "},
         {"M",
        "module M; "
        "import System; "
        "import OLib; "
        "public class P "
        "public static method Main(): int "
        "var u: uint := 4000000000u; var i: int? := -2000000000; "
        "var k := new OK1(); var r := new OR(); var p := new OP(); "
        "Console.WriteLine($\"{OG.L() ?? 1L} {k.V ?? 1L} {r.B ?? 1L}\"); "
        "p.Q := u; Console.WriteLine(p.Q ?? 1L); "
        "p.Q := i; Console.WriteLine(p.Q ?? 1L); "
        "return 0; "
        "end Main; "
        "end P; "}},
        "M");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7 7 7\n4000000000\n-2000000000\n");
}
