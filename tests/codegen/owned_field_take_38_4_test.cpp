// #11274, #11362, #11126, #11358: taking the value of an owned field.
//
// Language spec v0.387. §38.4: `move x.f` "transfers the owned field's value",
// and at a nullable field "a bare `move`" stores `null` in the same step; its
// receiver "is any object expression". §36.3, §37.5: a local that takes the value
// is an owned local: §38.3 drops the value an assignment displaces, and §37.5
// disposes it on every edge that leaves the scope. §37.6: a value lent to a plain
// parameter is a temporary, disposed after the call.
//
// Every row runs with AddressSanitizer and LeakSanitizer (runAotChecked) and
// loops, since one leaked allocation can stay reachable. `Q.Gone` counts the
// destructor runs.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `body` is the body of `Go(p: R, s: S, i: int): int`, run 50 times with the
// same `p` and `s`. The program prints the sum of its results, and the number
// of `Q` instances made and disposed after `p` and `s` are gone.
JitResult take(const std::string& body, const std::string& members = "") {
    return runAotChecked(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class Q\n"
        "  public static Made: int := 0;\n"
        "  public static Gone: int := 0;\n"
        "  public N: int;\n"
        "  public constructor(n: int)\n"
        "    N := n; Q.Made := Q.Made + 1;\n"
        "  end constructor;\n"
        "  destructor Q.Gone := Q.Gone + 1; end destructor;\n"
        "end Q;\n"
        "public class R\n"
        "  public owned F: Q? := null;\n"
        "  public owned E: Exception? := null;\n"
        "end R;\n"
        "public class S\n"
        "  public owned K: R := new R();\n"
        "  public property P: R => K;\n"
        "  public method Get(): R => K;\n"
        "end S;\n"
        "public class Bx<T>\n"
        "  public owned V: T?;\n"
        "  public constructor(owned v: T?) V := v; end constructor;\n"
        "end Bx;\n"
        "public class Program\n"
        "  static method Eat(owned q: Q): int return q.N; end Eat;\n" +
        members +
        "  static method Go(p: R, s: S, i: int): int\n" + body +
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    do\n"
        "      using var p := new R(); using var s := new S();\n"
        "      for var i in 0..<50 do t := t + Go(p, s, i); end;\n"
        "    end do;\n"
        "    Console.WriteLine($\"{t} {Q.Made - Q.Gone}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
}

// A move-only choice, and a class that owns one.
const char* const kChoice =
    "  public choice Rs Ok(owned v: Q), Er(m: int); end Rs;\n"
    "  public class Hc\n"
    "    public owned C: Rs? := null;\n"
    "  end Hc;\n";

// A function value that a call returns: `Mk.Make()()` is a call of it.
const char* const kMk =
    "  public class Mk\n"
    "    public static method Make(): () -> owned Q\n"
    "      return lambda() => new Q(3);\n"
    "    end Make;\n"
    "  end Mk;\n";

void expectClean(const JitResult& r, const char* out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// ---- the field that `move` leaves is null, whatever the receiver is (#11274)

BEZEL_TEST(owned_field_take, spec_38_4_receiver_is_a_field_of_a_field) {
    expectClean(take("    s.K.F := new Q(2); var x := (move s.K.F)!;\n"
                     "    var left := (if s.K.F = null then 0 else 100);\n"
                     "    return Eat(move x) + left;\n"),
                "100 0\n");
}

BEZEL_TEST(owned_field_take, spec_38_4_receiver_is_a_property_or_a_call) {
    expectClean(take("    s.K.F := new Q(2); var x := (move s.P.F)!;\n"
                     "    s.K.F := new Q(3); var y := (move s.Get().F)!;\n"
                     "    var left := (if s.K.F = null then 0 else 100);\n"
                     "    return Eat(move x) + Eat(move y) + left;\n"),
                "250 0\n");
}

BEZEL_TEST(owned_field_take, spec_38_4_receiver_is_evaluated_once) {
    expectClean(take("    p.F := new Q(2); Program.Calls := 0;\n"
                     "    var x := (move Program.Same(p).F)!;\n"
                     "    return Eat(move x) + Program.Calls;\n",
                     "  public static Calls: int := 0;\n"
                     "  static method Same<T>(r: T): T\n"
                     "    Program.Calls := Program.Calls + 1; return r;\n"
                     "  end Same;\n"),
                "150 0\n");
}

BEZEL_TEST(owned_field_take, spec_38_4_list_head_is_replaced_by_its_next) {
    JitResult r = runAotChecked(
        "module M;\n"
        "import System;\n"
        "public class Node\n"
        "  public V: int;\n"
        "  public owned Next: Node? := null;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end Node;\n"
        "public class List\n"
        "  public owned Head: Node? := null;\n"
        "  public method Push(v: int)\n"
        "    var n := new Node(v); n.Next := move Head; Head := n;\n"
        "  end Push;\n"
        "  public method Drop() Head := move Head!.Next; end Drop;\n"
        "  public method Reverse()\n"
        "    var prev: Node? := null; var cur := move Head;\n"
        "    while cur <> null do\n"
        "      var next := move cur!.Next; cur!.Next := prev;\n"
        "      prev := move cur; cur := move next;\n"
        "    end;\n"
        "    Head := prev;\n"
        "  end Reverse;\n"
        "end List;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<50 do\n"
        "      using var l := new List();\n"
        "      l.Push(1); l.Push(2); l.Push(3); l.Drop(); l.Reverse();\n"
        "      t := t * 0 + l.Head!.V * 10 + l.Head!.Next!.V;\n"
        "    end;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, "12\n");
}

// ---- a field of a built-in class, and of type `T` (#11362)

BEZEL_TEST(owned_field_take, spec_38_4_field_of_a_built_in_exception) {
    expectClean(take("    p.E := new ArgumentException(\"ab\");\n"
                     "    using var x := (move p.E)!;\n"
                     "    if p.E <> null then return 100; end;\n"
                     "    return x.Message.Length;\n"),
                "100 0\n");
}

BEZEL_TEST(owned_field_take, spec_38_4_field_of_a_generic_holder) {
    expectClean(take("    using var b := new Bx<Q>(new Q(2));\n"
                     "    using var c := new Bx<Bx<Q>>(new Bx<Q>(new Q(3)));\n"
                     "    var x := (move b.V)!; var y := (move c.V!.V)!;\n"
                     "    var left := (if b.V = null and c.V!.V = null then 0 else 100);\n"
                     "    return Eat(move x) + Eat(move y) + left;\n"),
                "250 0\n");
}

BEZEL_TEST(owned_field_take, spec_38_4_generic_body_takes_a_built_in_value) {
    expectClean(take("    using var a := new Bx<StringBuilder>(new StringBuilder(\"ab\"));\n"
                     "    using var b := new Bx<StringBuilder>(new StringBuilder(\"cd\"));\n"
                     "    using var c := new Bx<Array<int>>([1, 2]);\n"
                     "    return Use<StringBuilder>(a) + Pass<StringBuilder>(b) +\n"
                     "      Use<Array<int>>(c);\n",
                     "  static method Use<T>(b: Bx<T>): int\n"
                     "    using var y := move b.V; return (if b.V = null then 1 else 9);\n"
                     "  end Use;\n"
                     "  static method Sink<T>(owned v: T): () end Sink;\n"
                     "  static method Pass<T>(b: Bx<T>): int\n"
                     "    Sink<T>((move b.V)!); return 1;\n"
                     "  end Pass;\n"),
                "150 0\n");
}

// The ownership pass holds `x` as a borrow, so the field keeps the value and disposes
// it, also when an exception leaves the body.
BEZEL_TEST(owned_field_take, spec_38_4_generic_body_takes_its_own_field_and_throws) {
    expectClean(take("    try\n"
                     "      using var g := new Gh<Q>(); g.V := new Q(i); g.Go(i); return 1;\n"
                     "    catch e: ArgumentException => return 2; end try;\n",
                     "  public class Gh<T>\n"
                     "    public owned V: T? := null;\n"
                     "    public constructor() end constructor;\n"
                     "    public method Go(i: int)\n"
                     "      var x := move V;\n"
                     "      if i mod 2 = 0 then throw new ArgumentException(\"g\"); end;\n"
                     "    end Go;\n"
                     "  end Gh;\n"),
                "75 0\n");
}

// A destructor body takes the fields of its object, and of another one, as any other
// body does.
BEZEL_TEST(owned_field_take, spec_38_4_destructor_takes_a_field) {
    expectClean(take("    p.F := new Q(2);\n"
                     "    do using var d := new Dt(p); end do;\n"
                     "    return (if p.F = null then Program.Seen else 100);\n",
                     "  public static Seen: int := 0;\n"
                     "  public class Dt\n"
                     "    public owned B: StringBuilder? := new StringBuilder(\"abc\");\n"
                     "    public owned E: Exception? := new Exception(\"k\");\n"
                     "    public owned F: Q? := new Q(4);\n"
                     "    private _o: R;\n"
                     "    public constructor(o: R) _o := o; end constructor;\n"
                     "    destructor\n"
                     "      using var b := move B; using var e := move this.E;\n"
                     "      using var f := move F; using var g := move _o.F;\n"
                     "      var n := b!.Length + e!.Message.Length + f!.N + g!.N;\n"
                     "      Program.Seen := (if B = null and E = null and F = null then n else 100);\n"
                     "    end destructor;\n"
                     "  end Dt;\n"),
                "500 0\n");
}

BEZEL_TEST(owned_field_take, spec_38_4_bare_field_name_is_discarded) {
    expectClean(take("    using var h := new T(); return h.Drop();\n",
                     "  public class T\n"
                     "    public owned B: StringBuilder? := new StringBuilder(\"abc\");\n"
                     "    public owned E: Exception? := new Exception(\"k\");\n"
                     "    public owned A: Array<string>? := [\"a\", \"b\"];\n"
                     "    public method Drop(): int\n"
                     "      _ := move B; _ := move E; _ := (move A)!;\n"
                     "      return (if B = null and E = null and A = null then 1 else 100);\n"
                     "    end Drop;\n"
                     "  end T;\n"),
                "50 0\n");
}

// §37.5: "An owned local is disposed exactly once on every control-flow path". A
// local that disposes its value takes it from the call that made it, wherever that
// call stands in the initializer: here in the left operand of `??` (§36.4: "exactly
// one arm's value produced and discharged").
BEZEL_TEST(owned_field_take, spec_36_4_chain_call_in_the_left_operand_of_a_coalesce) {
    expectClean(take("    using var x := Mk.Make()() ?? new Q(8);\n"
                     "    return x.N;\n",
                     kMk),
                "150 0\n");
}

// §17.15: "the atom's value, type, and ownership classification are the body's". So
// a `using var` over an atom is the owner where it is the owner over the atom's body.
BEZEL_TEST(owned_field_take, spec_17_15_atom_body_takes_a_built_in_exception) {
    expectClean(take("    p.E := new ArgumentException(\"ab\");\n"
                     "    using var x := (var w := i; (move p.E)!);\n"
                     "    if p.E <> null then return 100; end;\n"
                     "    return x.Message.Length;\n"),
                "100 0\n");
}

// A cast over a fresh value as the value of a local. The compiler admits it and
// makes the local the owner. Whether §17.4 ("the result is additionally a borrow of
// `x`") with §37.6 admits it is an open question; what is admitted is disposed once
// (§37.5), directly, in an atom and in an arm of a join.
BEZEL_TEST(owned_field_take, spec_37_5_chain_call_under_a_cast) {
    expectClean(take("    using var x := Mk.Make()() as Object;\n"
                     "    using var y := (var w := i; (Mk.Make()() as Q)!);\n"
                     "    return (if x is Q then 1 else 100) + y.N;\n",
                     kMk),
                "200 0\n");
}

// Control: clean before the field take was changed. It is released twice by a fix
// that lets the local dispose the join and takes the value from the call only where
// no cast stands between them.
BEZEL_TEST(owned_field_take, spec_37_5_cast_chain_call_in_an_arm_of_a_join) {
    expectClean(take("    using var x := (if i mod 2 = 0 then Mk.Make()() as Object else null);\n"
                     "    using var y := (case i mod 3 of 0 => (Mk.Make()() as Q)!, _ => null);\n"
                     "    return (if x is Q then 1 else 2) + (y?.N ?? 0);\n",
                     kMk),
                "126 0\n");
}

// Control: clean before the field take was changed. A plain local over a cast holds
// a borrow of the cast's operand (§17.4), and the end of its scope drops the value
// that was assigned later. The first value leaks under a fix that hands the call
// under the cast to every local that is dropped at the end of its scope.
BEZEL_TEST(owned_field_take, spec_17_4_plain_local_over_a_cast_chain_call_is_overwritten) {
    expectClean(take("    var x: Object? := Mk.Make()() as Object;\n"
                     "    x := new Q(i);\n"
                     "    var y: Object? := (if i mod 2 = 0 then Mk.Make()() as Object else null);\n"
                     "    y := Mk.Make()();\n"
                     "    return (if x is Q then 1 else 100) + (if y is Q then 1 else 100);\n",
                     kMk),
                "100 0\n");
}

// An arm of the join is the call of a function value that a call returned, and the
// local is the one owner of the value of either arm (§36.4).
BEZEL_TEST(owned_field_take, spec_38_4_join_of_a_taken_field_and_a_chain_call) {
    expectClean(take("    p.F := new Q(2);\n"
                     "    using var x := (if i mod 2 = 0 then move p.F else Mk.Make()());\n"
                     "    using var y := (var w := 1; Mk.Make()());\n"
                     "    return x!.N + y.N;\n",
                     "  public class Mk\n"
                     "    public static method Make(): () -> owned Q\n"
                     "      return lambda() => new Q(3);\n"
                     "    end Make;\n"
                     "  end Mk;\n"),
                "275 0\n");
}

// ---- the local that takes the value owns it (#11126)

BEZEL_TEST(owned_field_take, spec_38_3_local_is_discarded_or_assigned) {
    expectClean(take("    p.F := new Q(2); var x := move p.F; _ := x;\n"
                     "    p.F := new Q(3); var y := move p.F; y := null;\n"
                     "    p.F := new Q(4); var z := (move p.F)!; z := new Q(5);\n"
                     "    return z.N;\n"),
                "250 0\n");
}

BEZEL_TEST(owned_field_take, spec_17_13_taken_built_in_value_is_discarded) {
    expectClean(take("    p.E := new ArgumentException($\"a{i}\"); _ := move p.E;\n"
                     "    using var a := new Bx<Array<string>>([$\"b{i}\", \"c\"]);\n"
                     "    using var b := new Bx<StringBuilder>(new StringBuilder(\"d\"));\n"
                     "    using var c := new Bx<EventSource<int>>(new EventSource<int>());\n"
                     "    _ := move a.V; _ := (move b.V)!; _ := move c.V;\n"
                     "    return (if p.E = null and a.V = null and b.V = null and c.V = null\n"
                     "      then 1 else 100);\n"),
                "50 0\n");
}

// §17.13: a join, an atom and a cast hand the taken value on to the discard, which
// disposes it, and the field is empty.
BEZEL_TEST(owned_field_take, spec_17_13_take_in_a_join_or_an_atom_is_discarded) {
    expectClean(take("    var full := 0;\n"
                     "    p.E := new ArgumentException($\"a{i}\");\n"
                     "    _ := (if i >= 0 then move p.E else null);\n"
                     "    if p.E <> null then full := full + 1; end;\n"
                     "    p.E := new ArgumentException($\"b{i}\");\n"
                     "    _ := (var w := i; move p.E);\n"
                     "    if p.E <> null then full := full + 1; end;\n"
                     "    p.E := new ArgumentException($\"c{i}\");\n"
                     "    _ := (case i of -1 => null, _ => move p.E as Object);\n"
                     "    if p.E <> null then full := full + 1; end;\n"
                     "    s.K.F := new Q(i); _ := (case i of -1 => null, _ => move s.K.F);\n"
                     "    if s.K.F <> null then full := full + 1; end;\n"
                     "    using var b := new Bx<StringBuilder>(new StringBuilder(\"d\"));\n"
                     "    _ := move b.V ?? new StringBuilder(\"e\");\n"
                     "    if b.V <> null then full := full + 1; end;\n"
                     "    using var c := new Bx<EventSource<int>>(new EventSource<int>());\n"
                     "    _ := (if i >= 0 then move c.V else null);\n"
                     "    if c.V <> null then full := full + 1; end;\n"
                     "    return full;\n"),
                "0 0\n");
}

// §17.13: a move-only choice taken from a field is discarded with its payload.
BEZEL_TEST(owned_field_take, spec_17_13_taken_owning_choice_is_discarded) {
    expectClean(take("    using var h := new Hc();\n"
                     "    h.C := Rs.Ok(new Q(i)); _ := move h.C;\n"
                     "    var full := (if h.C = null then 0 else 1);\n"
                     "    h.C := Rs.Ok(new Q(i));\n"
                     "    _ := (if i mod 2 = 0 then move h.C else Rs.Ok(new Q(1)));\n"
                     "    if i mod 2 = 0 and h.C <> null then full := full + 1; end;\n"
                     "    return full;\n",
                     kChoice),
                "0 0\n");
}

// §37.4: the slot of the local holds the choice itself, also where a lambda captures
// the local. A `case` with a `null` arm has the recorded type `Object?`, which must
// not make the disposal read the slot as an object.
BEZEL_TEST(owned_field_take, spec_37_4_captured_using_local_over_a_case_of_a_choice_or_null) {
    expectClean(take("    using var x := (case i mod 3 of 0 => Rs.Er(i), _ => null);\n"
                     "    var f := lambda() => (if x = null then 1 else 2);\n"
                     "    return f();\n",
                     kChoice),
                "67 0\n");
}

BEZEL_TEST(owned_field_take, spec_38_4_local_takes_through_a_bang) {
    expectClean(take("    p.F := new Q(2); using var x := (move p.F)!;\n"
                     "    p.F := new Q(3); var y := (move p.F)!;\n"
                     "    p.F := new Q(4);\n"
                     "    using var z := (if i mod 2 = 0 then move p.F else null);\n"
                     "    return x.N + y.N;\n"),
                "250 0\n");
}

BEZEL_TEST(owned_field_take, spec_37_5_exception_leaves_before_the_transfer) {
    expectClean(take("    p.F := new Q(2);\n"
                     "    try return Late(p, i);\n"
                     "    catch e: ArgumentException => return 1; end try;\n",
                     "  static method Late(p: R, i: int): int\n"
                     "    var x := (move p.F)!;\n"
                     "    if i mod 2 = 0 then throw new ArgumentException(\"k\"); end;\n"
                     "    return Eat(move x);\n"
                     "  end Late;\n"),
                "75 0\n");
}

// ---- an owned parameter that is returned has left the body (#11358)

// Three ways out: `return a` before the `try`, a throw that the body catches while
// it holds `a`, and `return a` inside the `try`.
BEZEL_TEST(owned_field_take, spec_37_5_owned_string_builder_parameter_is_returned) {
    expectClean(take("    using var c := Same(new StringBuilder(\"abc\"), i);\n"
                     "    return c.Length;\n",
                     "  static method Same(owned a: StringBuilder, i: int): owned StringBuilder\n"
                     "    if i mod 3 = 0 then return a; end;\n"
                     "    try\n"
                     "      if i mod 3 = 1 then throw new ArgumentException(\"k\"); end;\n"
                     "      return a;\n"
                     "    catch e: ArgumentException => return new StringBuilder(\"xy\"); end try;\n"
                     "  end Same;\n"),
                "133 0\n");
}

BEZEL_TEST(owned_field_take, spec_37_5_one_of_two_owned_parameters_is_returned) {
    expectClean(take("    using var q := Pick(new Q(1), new Q(2), i);\n"
                     "    using var e := Pick2(new Exception(\"a\"), new Exception(\"bc\"), i);\n"
                     "    return q.N + e.Message.Length;\n",
                     "  static method Pick(owned a: Q, owned b: Q, i: int): owned Q\n"
                     "    if i mod 2 = 0 then return a; end;\n"
                     "    return b;\n"
                     "  end Pick;\n"
                     "  static method Pick2(owned a: Exception, owned b: Exception, i: int): owned Exception\n"
                     "    if i mod 2 = 0 then return a; end;\n"
                     "    return b;\n"
                     "  end Pick2;\n"),
                "150 0\n");
}

// ---- a taken value that is lent to a plain parameter is a temporary

BEZEL_TEST(owned_field_take, spec_37_6_taken_value_is_lent_to_a_plain_parameter) {
    expectClean(take("    p.F := new Q(2); var n := Look((move p.F)!);\n"
                     "    p.F := new Q(3); n := n + Look((move p.F)!);\n"
                     "    using var h := new Bx<Array<int>>([1, 2, 3]);\n"
                     "    n := n + Count((move h.V)!);\n"
                     "    if p.F <> null or h.V <> null then return 100; end;\n"
                     "    return n;\n",
                     "  static method Look(q: Q): int => q.N;\n"
                     "  static method Count(a: Array<int>): int => a.Count;\n"),
                "400 0\n");
}

// The destructor of `Dt` lends its own fields by their bare names, and gives away
// a field of another object.
BEZEL_TEST(owned_field_take, spec_38_4_destructor_lends_a_field) {
    expectClean(take("    p.F := new Q(2);\n"
                     "    do using var d := new Dt(p); end do;\n"
                     "    return (if p.F = null then Program.Seen else 100);\n",
                     "  public static Seen: int := 0;\n"
                     "  public static method Len(b: StringBuilder): int => b.Length;\n"
                     "  public static method Look(q: Q): int => q.N;\n"
                     "  public static method Take(owned q: Q): int return q.N; end Take;\n"
                     "  public class Dt\n"
                     "    public owned B: StringBuilder? := new StringBuilder(\"abc\");\n"
                     "    public owned F: Q? := new Q(4);\n"
                     "    private _o: R;\n"
                     "    public constructor(o: R) _o := o; end constructor;\n"
                     "    destructor\n"
                     "      var n := Program.Len((move B)!) + Program.Look((move F)!);\n"
                     "      n := n + Program.Take((move _o.F)!);\n"
                     "      Program.Seen := (if B = null and F = null then n else 100);\n"
                     "    end destructor;\n"
                     "  end Dt;\n"),
                "450 0\n");
}

BEZEL_TEST(owned_field_take, spec_37_6_taken_value_is_lent_to_a_function_value) {
    expectClean(take("    p.F := new Q(2); p.E := new ArgumentException(\"abc\");\n"
                     "    using var b := new Bx<StringBuilder>(new StringBuilder(\"d\"));\n"
                     "    var f: (Q) -> int := lambda(q) => q.N;\n"
                     "    var g: (StringBuilder) -> int := lambda(q) => q.Length;\n"
                     "    var n := f((move p.F)!) + g((move b.V)!) + Text((move p.E)!);\n"
                     "    return (if p.E = null and b.V = null then n else 100);\n",
                     "  static method Text(e: Exception): int => e.Message.Length;\n"),
                "300 0\n");
}

// ---- a field of an imported class

// The type of an imported member carries its name without a syntax node.
BEZEL_TEST(owned_field_take, spec_38_4_field_of_an_imported_class) {
    std::vector<bezel::test::ModuleSource> mods;
    mods.push_back({"Lib",
        "module Lib;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class H\n"
        "  public owned L: IList<int>? := new Array<int>();\n"
        "  public owned B: StringBuilder? := new StringBuilder(\"ab\");\n"
        "  public owned C: EventSource<int>? := new EventSource<int>();\n"
        "  public owned E: Exception? := new Exception(\"abc\");\n"
        "  public static method Text(e: Exception): int => e.Message.Length;\n"
        "end H;\n"});
    mods.push_back({"Main",
        "module Main;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "import Lib;\n"
        "public class Program\n"
        "  static method Go(h: Lib.H): int\n"
        "    using var l := move h.L; var b := (move h.B)!; using var c := move h.C;\n"
        "    var n := b.Length + Lib.H.Text((move h.E)!);\n"
        "    return (if h.L = null and h.B = null and h.C = null and h.E = null\n"
        "      then n else 100);\n"
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<50 do using var h := new Lib.H(); t := t + Go(h); end;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"});
    expectClean(bezel::test::runAotModulesChecked(std::move(mods), "Main"), "250\n");
}
