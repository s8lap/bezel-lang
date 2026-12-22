// Regression tests for issue #9275 — §28.14 *The callee's bound* (v0.366).
//
// "A callee cannot see which form its call sites resolve, so its obligations
// above are checked against its bound, the objects a call site's resolution can
// name, and every store and every forward must be severed by each of them":
//
//   1. a constructor: the constructed object, `this`;
//   2. an instance or extension method whose return is not `owned`: the
//      receiver, `this`;
//   3. a static method, whose return is `owned`: the returned object;
//   4. an instance or extension method whose return is `owned`: both.
//
// THE DEFECT. The checker read `this` as the bound of every callee. So an
// owned-return method could store its callback in `this` while its caller
// bounded the captures by the returned object (row 1 is the issue's program, a
// use-after-free), and a static method could keep no callback at all, though
// its returned object bounds it.
//
// Every row is RED on the base: the reject rows compiled there (row 9 was
// rejected by §11.2 alone; rows 19 and 20 were rejected with a text that names
// `this`, which a static method does not have), the admitted rows were
// rejected. The admitted rows loop 200x under checked disposal, so a double release or a missed invocation
// of the forwarded closure shows.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The bound of item 4, of item 3 and of a frame-returning callee, as the
// diagnostics state it.
const char* kBothObjects =
    "the callee's bound of a method whose return is `owned` is both the "
    "receiver and the returned object";
const char* kReturnsFrame =
    "a member whose return type is a `Task` or an iterable returns a frame, "
    "which severs nothing the member forwards";

const char* kPrelude =
    "module P;\n"
    "import System.Threading;\n"
    "import System.Threading.Tasks;\n"
    "import System.Collections;\n"
    "public class Counter2\n"
    "  private _n: int := 0;\n"
    "  public method Hit() _n := _n + 1; end Hit;\n"
    "  public property N: int => _n;\n"
    "end Counter2;\n"
    "public class Token2\n"
    "  public constructor() end constructor;\n"
    "end Token2;\n"
    "public class Holder\n"
    "  private scoped _h: (() -> ())?;\n"
    "  public constructor(scoped h: () -> ()) _h := h; end constructor;\n"
    "  public method Fire() _h?(); end Fire;\n"
    "end Holder;\n"
    "public class Reader\n"
    "  private _c: Counter2;\n"
    "  public constructor(scoped c: Counter2) _c := c; end constructor;\n"
    "  public method Fire() _c.Hit(); end Fire;\n"
    "end Reader;\n";

// A Keeper whose member under test is `member`, and a Main that only prints.
JitResult runKeeper(const std::string& member) {
    return runAot(std::string(kPrelude) +
                  "public class Keeper\n"
                  "  private owned readonly _changed: EventSource<int> := "
                  "new EventSource<int>();\n"
                  "  private scoped _h: ((int) -> ())?;\n"
                  "  private _c: Counter2? := null;\n"
                  "  private method Reg(scoped h: (int) -> ()) _h := h; "
                  "end Reg;\n"
                  "  public method Fire(t: int) _h?(t); end Fire;\n" +
                  member +
                  "end Keeper;\n"
                  "public class Program\n"
                  "  public static method Main() Console.WriteLine(1); "
                  "end Main;\n"
                  "end Program;\n");
}

void expectReject(const JitResult& r, const char* diagnostic) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, diagnostic));
}

// An owned-return method, instance or `static`, that declares its frame as
// `frame` and returns the forward to `callee` (an iterator or `async` twin).
JitResult runFrameReturn(const std::string& mod, const std::string& frame,
                         const std::string& callee) {
    return runAot(std::string(kPrelude) +
                  "type Seq := IEnumerable<int>;\n"
                  "type SeqAgain := Seq;\n"
                  "type MaybeSeq := IEnumerable<int>?;\n"
                  "public class K\n"
                  "  public " + mod + "method Iter(scoped h: () -> ()): "
                  "owned IEnumerable<int> h(); yield return 1; end Iter;\n"
                  "  public " + mod + "async method Later(scoped h: () -> ()): "
                  "owned Task h(); await Task.Delay(1); end Later;\n"
                  "  public " + mod + "method M(scoped h: () -> ()): owned " +
                  frame + " return " + callee + "(h); end M;\n"
                  "end K;\n"
                  "public class Program\n"
                  "  public static method Main() Console.WriteLine(1); "
                  "end Main;\n"
                  "end Program;\n");
}

// 200 iterations of `body`, which adds each iteration's hits to `total`.
void expectTwoHundredHits(const std::string& decls, const std::string& body) {
    auto r = runAotChecked(std::string(kPrelude) + decls +
                           "public class Program\n"
                           "  public static method Main()\n"
                           "    var total := 0;\n"
                           "    for var i in 0..<200 do\n"
                           "      using var c := new Counter2();\n" +
                           body +
                           "      total := total + c.N;\n"
                           "    end;\n"
                           "    Console.WriteLine(total);\n"
                           "  end Main;\n"
                           "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

}  // namespace

// ---- item 4: an owned-return instance method --------------------------------

// 1 — THE ISSUE'S PROGRAM. The caller bounds the captures by `tk` (form 2),
// `c` is disposed after it, and the later `Fire` read the freed counter.
BEZEL_TEST(callee_bound_9275,
           owned_return_method_store_in_this_rejected_spec_28_14_item_4) {
    auto r = runAot(
        "module P;\n"
        "public class Counter2\n"
        "  private _n: int := 0;\n"
        "  public method Hit(t: double) _n := _n + 1; end Hit;\n"
        "end Counter2;\n"
        "public class Token2\n"
        "  public constructor() end constructor;\n"
        "end Token2;\n"
        "public class Keeper\n"
        "  private scoped _h: ((double) -> ())?;\n"
        "  public method Keep(scoped h: (double) -> ()): owned Token2\n"
        "    _h := h;\n"
        "    return new Token2();\n"
        "  end Keep;\n"
        "  public method Fire(t: double) _h?(t); end Fire;\n"
        "end Keeper;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    using var k := new Keeper();\n"
        "    do\n"
        "      using var c := new Counter2();\n"
        "      using var tk := k.Keep(lambda(t) => c.Hit(t));\n"
        "    end;\n"
        "    k.Fire(2.0);\n"
        "  end Main;\n"
        "end Program;\n");
    expectReject(r, kBothObjects);
}

// 2 — "error: the same — a `+=` statement is never the returned value".
BEZEL_TEST(callee_bound_9275,
           owned_return_method_event_add_assign_rejected_spec_28_14_keep_all) {
    expectReject(runKeeper("  public method K(scoped h: (int) -> ()): owned "
                           "Token2 _changed += h; return new Token2(); "
                           "end K;\n"),
                 kBothObjects);
}

// 3 — a forward on `this` that is not the returned value.
BEZEL_TEST(callee_bound_9275,
           owned_return_method_unreturned_forward_on_this_rejected_spec_28_14) {
    expectReject(runKeeper("  public method K(scoped h: (int) -> ()): owned "
                           "Token2 this.Reg(h); return new Token2(); "
                           "end K;\n"),
                 kBothObjects);
}

// 4 — the closure that captures the callback carries it to the same sink.
BEZEL_TEST(callee_bound_9275,
           owned_return_method_unreturned_carrier_rejected_spec_28_14_28_3) {
    expectReject(runKeeper("  public method K(scoped h: (int) -> ()): owned "
                           "Token2 _changed.Add(lambda(t) => h(t)); "
                           "return new Token2(); end K;\n"),
                 kBothObjects);
}

// 5 — class-typed: "an instance method whose return is `owned` stores such a
// parameter neither directly nor through a forward".
BEZEL_TEST(callee_bound_9275,
           owned_return_method_class_typed_store_rejected_spec_28_14) {
    expectReject(runKeeper("  public method K(scoped c: Counter2): owned "
                           "Token2 _c := c; return new Token2(); end K;\n"),
                 kBothObjects);
}

// 6 — a frame severs nothing its body forwards, the returned call included.
BEZEL_TEST(callee_bound_9275,
           owned_return_async_method_returned_forward_rejected_spec_28_14) {
    expectReject(runKeeper("  public async method K(scoped h: (int) -> ()): "
                           "owned OwningTask<Subscription> "
                           "return _changed.Subscribe(h); end K;\n"),
                 kReturnsFrame);
}

// ---- item 2: what a call on `this` has to reach -----------------------------

// 7 — `Register`'s bound omits its receiver (stdlib §6.1), "reached on `this`
// from an extension member".
BEZEL_TEST(callee_bound_9275,
           extension_register_on_this_not_severed_by_receiver_spec_28_14) {
    auto r = runAot(
        "module P;\n"
        "import System.Threading;\n"
        "public extension CancellationToken\n"
        "  public method OnC(scoped cb: () -> ()) this.Register(cb); end OnC;\n"
        "end extension;\n"
        "public class Program\n"
        "  public static method Main() Console.WriteLine(1); end Main;\n"
        "end Program;\n");
    expectReject(r,
                 "`cb` is a `scoped` parameter — it may be forwarded only to "
                 "another `scoped` parameter of a call on the same bounding "
                 "object (`this`)");
}

// 8 — "a function-value invocation names no receiver": `this.Fn(h)` calls the
// value the property holds, not a member of `this`.
BEZEL_TEST(callee_bound_9275,
           function_value_property_call_is_not_a_call_on_this_spec_28_14) {
    expectReject(runKeeper("  private static method Drop(scoped h: (int) -> "
                           "()): owned Token2 return new Token2(); end Drop;\n"
                           "  public property Fn: (scoped (int) -> ()) -> "
                           "owned Token2 => Drop;\n"
                           "  public method K(scoped h: (int) -> ()) "
                           "_ := this.Fn(h); end K;\n"),
                 "`h` is a `scoped` parameter — it may be forwarded only to "
                 "another `scoped` parameter of a call on the same bounding "
                 "object (`this`)");
}

// ---- the bound is read at the implemented declaration too -------------------

// 9 — an unmarked frame return implementing an `owned` one (§11.2 lets either
// spelling match) is in item 4.
BEZEL_TEST(callee_bound_9275,
           implementation_reads_interface_owned_return_spec_28_14_11_2) {
    auto r = runAot(
        "module P;\n"
        "import System.Collections;\n"
        "public interface IWatch\n"
        "  method Watch(scoped h: () -> ()): owned IEnumerable<int>;\n"
        "end IWatch;\n"
        "public class W: IWatch\n"
        "  private scoped _h: (() -> ())?;\n"
        "  public method Watch(scoped h: () -> ()): IEnumerable<int>\n"
        "    _h := h;\n"
        "    yield return 1;\n"
        "  end Watch;\n"
        "end W;\n"
        "public class Program\n"
        "  public static method Main() Console.WriteLine(1); end Main;\n"
        "end Program;\n");
    expectReject(r, kReturnsFrame);
}

// ---- item 3: a static method keeps by a returned forward --------------------

// 10 — "admitted: a static method's bound is the returned object".
BEZEL_TEST(callee_bound_9275,
           static_method_returned_register_admitted_spec_28_14_watching) {
    expectTwoHundredHits(
        "public static class Reg\n"
        "  public static method Watching(tok: CancellationToken, "
        "scoped cb: () -> ()): owned Subscription => tok.Register(cb);\n"
        "end Reg;\n",
        "      using var src := new CancellationTokenSource();\n"
        "      using var s := Reg.Watching(src.Token, lambda() => c.Hit());\n"
        "      src.Cancel();\n");
}

// 11 — the returned constructor call, in both body forms and both parameter
// kinds (`Open` is §28.14's static factory).
BEZEL_TEST(callee_bound_9275,
           static_factory_returned_constructor_admitted_spec_28_14_open) {
    expectTwoHundredHits(
        "public static class Make\n"
        "  public static method Hold(scoped h: () -> ()): owned Holder "
        "=> new Holder(h);\n"
        "  public static method Open(scoped c: Counter2): owned Reader\n"
        "    return new Reader(scoped c);\n"
        "  end Open;\n"
        "end Make;\n",
        "      do\n"
        "        using var h := Make.Hold(lambda() => c.Hit());\n"
        "        if i mod 2 = 0 then h.Fire(); end;\n"
        "        using var r := Make.Open(scoped c);\n"
        "        if i mod 2 = 1 then r.Fire(); end;\n"
        "      end;\n");
}

// 12 — a function value whose declared return is `owned` is a callee bounded by
// its returned object (item 3).
BEZEL_TEST(callee_bound_9275,
           static_method_returned_function_value_call_admitted_spec_28_14) {
    expectTwoHundredHits(
        "public static class Make\n"
        "  public static method Hold(scoped h: () -> ()): owned Holder "
        "=> new Holder(h);\n"
        "  public static method Via(f: (scoped () -> ()) -> owned Holder, "
        "scoped h: () -> ()): owned Holder => f(h);\n"
        "end Make;\n",
        "      using var h := Make.Via(Make.Hold, lambda() => c.Hit());\n"
        "      h.Fire();\n");
}

// ---- items 1 and 2: form 1 composed with form 3's placement -----------------

// 13 — a constructor call directly assigned to an `owned` field of `this` is
// severed by `this`, in a constructor and in an unowned-return method.
BEZEL_TEST(callee_bound_9275,
           constructor_forward_placed_in_owned_field_admitted_spec_28_14) {
    expectTwoHundredHits(
        "public class Parent\n"
        "  private owned _a: Holder;\n"
        "  private owned _b: Reader? := null;\n"
        "  public constructor(scoped h: () -> ()) _a := new Holder(h); "
        "end constructor;\n"
        "  public method Attach(scoped c: Counter2) "
        "_b := new Reader(scoped c); end Attach;\n"
        "  public method Fire(first: bool)\n"
        "    if first then _a.Fire(); else _b?.Fire(); end;\n"
        "  end Fire;\n"
        "end Parent;\n",
        "      using var p := new Parent(lambda() => c.Hit());\n"
        "      p.Attach(scoped c);\n"
        "      p.Fire(i mod 2 = 0);\n");
}

// ---- a frame return, however its type is spelled ----------------------------
//
// "a callee whose declared return type is mint-announcing … whose return is
// `owned` keeps no callback", and the announcement table reads that type "with
// nullability stripped (`Task?`, `IEnumerable<T>?` … qualify)" (§28.3.5). An
// alias is its target (§27.8).

// 14 — a nullable iterable.
BEZEL_TEST(callee_bound_9275,
           nullable_iterable_return_is_a_frame_rejected_spec_28_14_28_3_5) {
    expectReject(runFrameReturn("", "IEnumerable<int>?", "this.Iter"),
                 kReturnsFrame);
}

// 15 — a nullable task.
BEZEL_TEST(callee_bound_9275,
           nullable_task_return_is_a_frame_rejected_spec_28_14_28_3_5) {
    expectReject(runFrameReturn("", "Task?", "this.Later"), kReturnsFrame);
}

// 16 — an alias of an iterable.
BEZEL_TEST(callee_bound_9275,
           aliased_iterable_return_is_a_frame_rejected_spec_28_14_27_8) {
    expectReject(runFrameReturn("", "Seq", "this.Iter"), kReturnsFrame);
}

// 17 — an alias of that alias, and its nullable form.
BEZEL_TEST(callee_bound_9275,
           nested_alias_return_is_a_frame_rejected_spec_28_14_27_8) {
    expectReject(runFrameReturn("", "SeqAgain", "this.Iter"), kReturnsFrame);
    expectReject(runFrameReturn("", "SeqAgain?", "this.Iter"), kReturnsFrame);
}

// 18 — an alias of a nullable iterable.
BEZEL_TEST(callee_bound_9275,
           alias_of_nullable_return_is_a_frame_rejected_spec_28_14_28_3_5) {
    expectReject(runFrameReturn("", "MaybeSeq", "this.Iter"), kReturnsFrame);
}

// 19 — a static method's returned forward (item 3) keeps nothing behind a
// frame either.
BEZEL_TEST(callee_bound_9275,
           static_frame_return_spellings_rejected_spec_28_14_item_3) {
    for (const char* frame : {"IEnumerable<int>?", "SeqAgain", "MaybeSeq"})
        expectReject(runFrameReturn("static ", frame, "K.Iter"),
                     kReturnsFrame);
    expectReject(runFrameReturn("static ", "Task?", "K.Later"), kReturnsFrame);
}

// 20 — a static method has no `this`, so its rejection offers no store in it
// and no call on it.
BEZEL_TEST(callee_bound_9275,
           static_method_diagnostic_offers_nothing_on_this_spec_28_14) {
    auto r = runKeeper(
        "  public static method Give(scoped h: (int) -> ()): (int) -> () "
        "return h; end Give;\n"
        "  public static method Drop(k: Keeper, scoped h: (int) -> ()) "
        "k.Reg(h); end Drop;\n"
        "  public static method Put(k: Keeper, scoped c: Counter2) "
        "k._c := c; end Put;\n");
    expectReject(r,
                 "`h` is a `scoped` parameter — it may only be invoked, or "
                 "forwarded to a `scoped` parameter of the call the method "
                 "returns; it may not be returned");
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "a `static` method may not store a `scoped` borrow parameter"));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(r, "`this`"));
}
