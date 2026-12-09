// fix #9293 (§28.14 "Scoped callback parameters: storage-bounded capture",
// v0.361; §27.6 "Method references", v0.361) — a BARE instance method group
// at a `scoped` ctor parameter.
//
// THE DEFECT. §28.14 admits a capture-bearing argument at a `scoped`
// parameter only when the call's BOUNDING OBJECT resolves to a `using var`
// local or to `this`:
//
//   "A closure argument capturing locals or parameters is admitted iff the
//    bounding object resolves to one of: a `using var`/`await using var`
//    local `L` … or **`this`** (per forms 3/4 …) where every captured source
//    is `this` itself or a value whose borrow provably originates from
//    `this` … A bounding object that is none of the admitted resolutions — a
//    plain expression, a parameter, a returned value that reaches no admitted
//    slot — admits no capture-bearing arguments (capture-free callbacks are
//    always admitted)."
//
// The BARE spelling of an enclosing-type instance method forms the SAME
// function value as the qualified spelling: §27.6 — "instance methods (the
// instance is captured at formation — by reference for class- or
// interface-typed receivers …)" — and §2.7's bare-name lookup finds the
// enclosing type's own member, so the receiver is the implicit `this`. The
// two spellings are therefore ONE function value and must receive ONE
// admission verdict. They did not:
//
//   `return new H(this.Get);`  REJECTED — "a capture-bearing closure is not
//                                admitted here: the call's bounding object
//                                does not resolve to a `using var`/`await
//                                using var` local or to `this` (§28.14 …)"
//   `return new H(Get);`       ACCEPTED — no diagnostic at all.
//
// The `return`ed construction has no bounding object (form 1's constructed
// object "reaches no admitted slot"), so the capture-bearing argument must be
// rejected — the qualified spelling's verdict. The bare spelling slipped
// through because the caller-side admission's capture enumeration saw the
// qualified spelling's receiver (`this`) and had no arm for the bare one.
//
// THE ROOT CAUSE. `MethodOwnership::checkScopedAdmission`
// (src/ownership/Ownership_Checks.cpp) — the argument-form dispatch's
// bare-`IdentifierExpr` arm read a `MethodSymbol` and returned
// unconditionally:
//
//     // Bare method reference. A static method captures nothing; an
//     // instance method captures `this` (which outlives every local).
//     (void)ms;
//     return;
//
// The capture's lifetime is not what admits the argument — the BOUNDING
// OBJECT is — so the arm skipped the whole admission.
//
// THE FIX. The arm now distinguishes the two cases the comment conflated:
// a STATIC method group captures nothing ("capture-free callbacks are always
// admitted", §28.14) and is still admitted wherever it is passed; an
// INSTANCE one captures the implicit `this` and is judged by the same
// bounding-object resolution the qualified spelling reaches — so the two
// spellings agree at every bounding shape:
//
//   `return new H(Get);`        REJECTED  (was ACCEPTED)
//   `return new H(this.Get);`   REJECTED  (unchanged)
//   `using var h := new H(Get);`         ADMITTED (unchanged)
//   `new H(Get);` where `Get` is STATIC  ADMITTED (unchanged)
//
// ORACLE. `runAot` — the shipping AOT path (the whole front-end, the
// ownership pass included). The row asserts the REJECTION and the §28.14
// diagnostic that states it; on the pre-fix tree the program COMPILES and
// RUNS (printing `5`), so the row is red there — the shape the issue
// describes, pinned.
//
// The MUST-STILL-ADMIT shapes (the `using var` bound, the static group) are
// NOT rows here: they are green on the base, so they pin nothing. They are
// left as conformance-corpus candidates under the lane's
// `probes/corpus-candidates/` directory.
//
// THE VALUE-SHAPED RECEIVER (the second row, below). The fix above judged the
// capture of the implicit `this` as capture-bearing for EVERY receiver kind.
// §27.6 (v0.361) captures a value-shaped receiver BY COPY — "the instance is
// captured at formation — by reference for class- or interface-typed
// receivers, by copy for value-shaped receivers — a record, an enum, a
// copyable choice …" — and §9.4 (v0.361, *The receiver value is fixed at the
// call*) reads what that copy contributes: "The capture contributes to the
// closure's source set exactly what a captured local of the receiver's type
// contributes: nothing where the type holds no borrows (§3.6), so such a
// closure is CAPTURE-FREE and goes wherever a capture-free function value
// goes — returned, stored, passed to a set-erasing position". A record
// receiver that holds no borrow therefore forms a capture-free closure, and
// §28.14 admits a capture-free callback everywhere ("capture-free callbacks
// are always admitted") — the `return`ed construction is no obstacle.
// MEASURED: r30-c1 compiles the program below and prints 7; the fix above
// REJECTS it ("a capture-bearing closure is not admitted here: the call's
// bounding object does not resolve to a `using var`/`await using var` local or
// to `this` (§28.14 …)"), a false rejection. The QUALIFIED twin
// `new H(this.Get)` was already wrongly rejected on the base — the same
// predicate, the same `this` capture entry — and the same guard admits it.
//
// The second row is a gtest BOUNDARY CONTROL (lane contract §7): the admit
// verdict is decided by a spec sentence, but the check a corpus case cannot
// express is the LEAK one — `assertNoLeak` over 200 iterations of the
// formation — so the row lives here; the plain admit shape is also left as a
// conformance-corpus candidate under the lane's `probes/corpus-candidates/`
// directory.

// THE GENERIC RECORD RECEIVER (fix-forward 2, the rows from `generic_` on).
// The value-kind guard above read a GENERIC record receiver at its
// DECLARATION, where a bare `T` component reads as borrow-free. §9.4 (v0.361):
// "For a generic value kind both counts are read at each instantiation (§3.6
// rule 2)", and §9.7: "Reference-typed fields in records are always borrows".
// So `record Rec<T>(x: T) where T: class, IGet` holds a borrow at `Rec<C>`,
// and a closure over its receiver — `this.Get`, a lambda over `this`, the bare
// `Get` — captures a copy of that borrow: capture-bearing, so §28.14 rejects
// it at a `return`ed construction. MEASURED on the guard's tree (review
// rev-m25): each such program is ADMITTED and is a heap-use-after-free at
// run time; the same through `extension Rec<T>` and through an extension over
// an imported `RG<T> where T: class`. Every such row is RED on that tree (the
// program compiles) and GREEN with the fix (rejected, with the §28.14
// diagnostic). The `Rec<int>` admit twin is spec-decided and green on the
// base, so it is a conformance-corpus candidate, not a row.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;
using bezel::test::runAotModulesChecked;
using bezel::test::runAotChecked;

namespace {

// The issue's literal repro (#9293): a `scoped` ctor parameter on a holder
// class, and a factory method that hands it the BARE instance method group of
// the enclosing type — the same function value `this.Get` forms.
const char kRepro[] =
    "module M; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public class P "
    "  public method Get(): int => 5; "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "  public static method Main(): int "
    "    var p := new P(); "
    "    using var h := p.Make(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end P;";

// The VALUE-SHAPED twin of the repro: the same `scoped` ctor parameter and
// the same BARE instance method group, but the enclosing type is a RECORD
// whose component holds no borrow — so the receiver is captured BY COPY
// (§27.6) and the capture contributes nothing to the closure's source set
// (§9.4). The program's own repro loop runs the formation 200 times (a
// per-formation cell leak cannot hide under the sanitizer's noise) and prints
// the answer it got — 7.
const char kValueReceiverRepro[] =
    "module M; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public record R(v: int) "
    "  public method Get(): int => v; "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "end R; "
    "public class P "
    "  public static method Main(): int "
    "    var total := 0; "
    "    for var j in 0..<200 do "
    "      var r := new R(7); "
    "      using var h := r.Make(); "
    "      total := total + h.Run(); "
    "    end; "
    "    Console.WriteLine(total / 200); "
    "    return 0; "
    "  end Main; "
    "end P;";

// The review's generic-record repro (rev-m25 g06): a record over a class
// type parameter, whose member hands a closure over its receiver to the
// `scoped` ctor parameter of a `return`ed construction. `%VIS%` is the
// record's visibility, `%ARG%` the closure argument.
std::string genericRecordRepro(const std::string& vis, const std::string& arg) {
    return "module M; "
           "public class H "
           "  private scoped cb: () -> int; "
           "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
           "  public method Run(): int => cb(); "
           "end H; "
           "public interface IGet "
           "  method Get(): int; "
           "end IGet; "
           "public class C: IGet "
           "  public v: int; "
           "  public constructor(x: int) v := x; end constructor; "
           "  public method Get(): int => v; "
           "end C; " +
           vis +
           "record Rec<T>(x: T) where T: class, IGet "
           "  public method Get(): int => x.Get(); "
           "  public method Make(): owned H "
           "    return new H(" + arg + "); "
           "  end Make; "
           "end Rec; "
           "public static class Program "
           "  public static method Mk(): owned H "
           "    var c := new C(7); "
           "    var r := new Rec<C>(c); "
           "    return r.Make(); "
           "  end Mk; "
           "  public static method Main(): int "
           "    using var h := Mk(); "
           "    Console.WriteLine(h.Run()); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// The review's extension repro (rev-m25 g04_ext_generic_lambda): the closure
// is formed in a `public` member of `extension Rec<T>`; `Rec<C>`'s component
// is a borrow of `holder.c`, which is replaced (and disposed) before the
// closure runs.
const char kGenericExtensionRepro[] =
    "module M; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public interface IGet "
    "  method Get(): int; "
    "end IGet; "
    "public class C: IGet "
    "  public v: int; "
    "  public constructor(x: int) v := x; end constructor; "
    "  public method Get(): int => v; "
    "end C; "
    "public record Rec<T>(x: T) where T: IGet "
    "  public method Get(): int => x.Get(); "
    "end Rec; "
    "extension Rec<T> where T: IGet "
    "  public method Make(): owned H "
    "    return new H(lambda(): int => this.Get()); "
    "  end Make; "
    "end; "
    "public class Holder "
    "  public owned c: C; "
    "  public constructor() c := new C(7); end constructor; "
    "end Holder; "
    "public static class Program "
    "  public static method Main(): int "
    "    var holder := new Holder(); "
    "    var r := new Rec<C>(holder.c); "
    "    var h := r.Make(); "
    "    holder.c := new C(8); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The review's cross-module repro (rev-m25 x3): the generic record is
// IMPORTED (`RG<T> where T: class`), and the importer's extension over it
// forms the closure.
const char kImportedGenericLib[] =
    "module Lib9293G; "
    "public class Log "
    "  public v: int; "
    "  public constructor(x: int) v := x; end constructor; "
    "end Log; "
    "public record RG<T>(x: T) where T: class "
    "  public method Get(): int => 3; "
    "end RG;";
const char kImportedGenericApp[] =
    "module App9293G; "
    "import Lib9293G; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "extension RG<T> where T: class "
    "  public method Make(): owned H "
    "    return new H(lambda(): int => this.Get()); "
    "  end Make; "
    "end; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var l := new Log(7); "
    "    var r := new RG<Log>(l); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// fix-forward 2's CROSS-MODULE leg: a PUBLIC generic record whose own member
// hands `this.Get` to a `scoped` parameter with no bounding object. The
// exporting module names no instantiation; the importer names `Rec<C>`
// (rejected there, from the requirement the library's metadata ships) or
// `Rec<int>` (admitted: capture-free there, §9.4).
const char kPublicGenericRecordLib[] =
    "module Lib9293P; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public record Rec<T>(x: T) "
    "  public method Get(): int => 7; "
    "  public method Make(): owned H "
    "    return new H(this.Get); "
    "  end Make; "
    "end Rec;";
const char kPublicGenericRecordAppAtClass[] =
    "module App9293P; "
    "import Lib9293P; "
    "public class C "
    "  public v: int; "
    "  public constructor(x: int) v := x; end constructor; "
    "end C; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var c := new C(7); "
    "    var r := new Rec<C>(c); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kPublicGenericRecordAppAtInt[] =
    "module App9293Q; "
    "import Lib9293P; "
    "public static class Program "
    "  public static method Main(): int "
    "    var r := new Rec<int>(1); "
    "    using var h := r.Make(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// A CHAIN: an internal generic record `Outer<U>` names `Rec<U>`, and only
// `Outer<C>`'s site makes `Rec`'s argument a reference type.
const char kChainedInstantiationRepro[] =
    "module M; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public interface IGet "
    "  method Get(): int; "
    "end IGet; "
    "public class C: IGet "
    "  public v: int; "
    "  public constructor(x: int) v := x; end constructor; "
    "  public method Get(): int => v; "
    "end C; "
    "record Rec<T>(x: T) where T: class, IGet "
    "  public method Get(): int => x.Get(); "
    "  public method Make(): owned H "
    "    return new H(this.Get); "
    "  end Make; "
    "end Rec; "
    "record Outer<U>(u: U) where U: class, IGet "
    "  public method Mk(): owned H "
    "    var r := new Rec<U>(u); "
    "    return r.Make(); "
    "  end Mk; "
    "end Outer; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var c := new C(7); "
    "    var o := new Outer<C>(c); "
    "    return o.Mk(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

bool diagContains(const JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// §28.14 (v0.361): the bare instance method group is a capture-bearing
// argument (§27.6 — the instance is captured at formation) at a `scoped`
// parameter, and the `return`ed construction resolves no bounding object —
// so it is rejected, exactly as the qualified `this.Get` spelling is.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           bare_instance_method_group_at_scoped_ctor_param_rejected) {
    JitResult r = runAot(kRepro);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagContains(r, "a capture-bearing closure is not admitted here"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§28.14"));
}

// §9.4 (v0.361, *The receiver value is fixed at the call*) + §27.6 (v0.361)
// + §28.14 (v0.361): the VALUE-SHAPED receiver — a record that holds no
// borrow — is captured BY COPY, so the capture contributes nothing to the
// closure's source set and the closure is CAPTURE-FREE; §28.14 admits a
// capture-free callback wherever it is passed. The program compiles, runs,
// prints 7 and leaks nothing over 200 formations.
//
// RED without the value-kind guard: the program is REJECTED at compile time
// ("a capture-bearing closure is not admitted here: the call's bounding object
// does not resolve to a `using var`/`await using var` local or to `this`
// (§28.14 …)"), so the row fails — the program never runs.
//
// ORACLE. `runAotChecked` — the shipping AOT path under the ASan/LSan net
// (the checked oracle the neighbouring #9216 rows use; the row asserts a
// LEAK, which a plain `runAot` cannot see).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           value_receiver_bare_instance_method_group_at_scoped_ctor_param_admitted) {
    JitResult r = runAotChecked(kValueReceiverRepro);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// fix-forward 2: the GENERIC record receiver (§9.4 "For a generic value kind
// both counts are read at each instantiation (§3.6 rule 2)", §9.7, §27.6,
// §28.14, v0.361). Each row is the review's measured heap-use-after-free:
// RED on the value-kind guard's tree (the program compiles, and runs reading
// a disposed `C`), GREEN with the fix (rejected at compile time with the
// §28.14 diagnostic). The common needle is the rule's own phrase — the
// closure is a capture-bearing closure §28.14 does not admit here.
// ---------------------------------------------------------------------------
namespace {
void expectGenericReceiverRejected(const JitResult& r) {
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, "capture-bearing closure"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§28.14"));
}
}  // namespace

// `public record Rec<T>` at `Rec<C>`: the QUALIFIED `this.Get`.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           generic_record_receiver_this_method_group_at_class_arg_rejected) {
    expectGenericReceiverRejected(
        runAot(genericRecordRepro("public ", "this.Get")));
}

// The same, through a LAMBDA over `this`.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           generic_record_receiver_lambda_over_this_at_class_arg_rejected) {
    expectGenericReceiverRejected(runAot(
        genericRecordRepro("public ", "lambda(): int => this.Get()")));
}

// The same, through the BARE method group `Get`.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           generic_record_receiver_bare_method_group_at_class_arg_rejected) {
    expectGenericReceiverRejected(runAot(genericRecordRepro("public ", "Get")));
}

// An INTERNAL generic record is decided at each instantiation (§3.6 rule 2):
// the `Rec<C>` site names the instantiation whose receiver value holds a
// borrow, and is rejected there.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           internal_generic_record_rejected_at_the_class_instantiation_site) {
    JitResult r = runAot(genericRecordRepro("", "this.Get"));
    expectGenericReceiverRejected(r);
    BEZEL_EXPECT_TRUE(diagContains(r, "this site names `Rec<C>`"));
}

// The instantiation reached through a CHAIN (`Outer<C>` names `Rec<U>` at
// `U = C`) is rejected at the `Outer<C>`-reached `Rec<U>` site.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           internal_generic_record_rejected_through_a_chained_instantiation) {
    JitResult r = runAot(kChainedInstantiationRepro);
    expectGenericReceiverRejected(r);
    BEZEL_EXPECT_TRUE(
        diagContains(r, "this site names `Outer<C>`, which instantiates `Rec<C>`"));
}

// `extension Rec<T>`: the extension head carries the type arguments, so the
// extended receiver is read at each instantiation too (§26.7, §9.4).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           generic_extension_receiver_lambda_over_this_at_class_arg_rejected) {
    expectGenericReceiverRejected(runAot(kGenericExtensionRepro));
}

// An extension over an IMPORTED generic record: `RG<Log>` holds a borrow.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           imported_generic_record_extension_lambda_at_class_arg_rejected) {
    const std::vector<ModuleSource> mods{
        ModuleSource{"Lib9293G", kImportedGenericLib},
        ModuleSource{"App9293G", kImportedGenericApp}};
    expectGenericReceiverRejected(runAotModules(mods, "App9293G"));
}

// §9.4, §3.6 rule 2, §28.14, §2.8.2 clause 2 (v0.361): the importer's
// `Rec<C>` site is rejected from the requirement the library's metadata
// ships (MetaGenericParam::requiresBorrowFreeReceiver). RED on e49f83fdc
// (admitted) and on the parent commit (the LIBRARY is rejected, with the
// closure-site message, so the site needle is absent).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           imported_public_generic_record_rejected_at_the_importers_class_site) {
    std::vector<ModuleSource> mods{
        ModuleSource{"Lib9293P", kPublicGenericRecordLib},
        ModuleSource{"App9293P", kPublicGenericRecordAppAtClass}};
    JitResult r = runAotModules(mods, "App9293P");
    expectGenericReceiverRejected(r);
    BEZEL_EXPECT_TRUE(diagContains(r, "this site names `Rec<C>`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "a member of the imported record `Rec`"));
}

// The BOUNDARY CONTROL for the row above (a corpus case cannot express it:
// the corpus is single-module, `skip:multi-module`). §9.4: at `Rec<int>` the
// receiver holds no borrow, so `this.Get` is capture-free, and "capture-free
// callbacks are always admitted" (§28.14). RED on the parent commit (the
// library is rejected) and on r30-c1; RED under the plausible wrong fix that
// rejects every importer site of a flagged record whatever its argument.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           imported_public_generic_record_admitted_at_the_importers_int_site) {
    std::vector<ModuleSource> mods{
        ModuleSource{"Lib9293P", kPublicGenericRecordLib},
        ModuleSource{"App9293Q", kPublicGenericRecordAppAtInt}};
    JitResult r = runAotModulesChecked(mods, "App9293Q");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
    assertNoLeak(r);
}
