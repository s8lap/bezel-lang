// Regression test for issue #10813 — TWO leaves of ONE generic family, each
// widening its virtual member's parameter to a DIFFERENT nullable record
// payload, made bezelc emit MALFORMED IR, so the whole module failed LLVM's
// verifier and the program never compiled.
//
// THE RULE. §12.1 (v0.363): "an override may declare a parameter as `T?`
// where the overridden member declares `T`". §14.1: a generic class
// instantiates its base with CONCRETE type arguments, so
// `class E1<U>: VB<R>` is a `VB<R>` and `class E2<U>: VB<S>` is a `VB<S>` —
// two DIFFERENT instantiations of one family. §7.2: a nullable record is the
// tagged `{i8 hasValue; T}` carrier, and the carrier's payload is the
// CONCRETE record — so each leaf's own widened parameter has its OWN carrier
// (`{ i8, %record.R }` for E1, `{ i8, %record.S }` for E2).
//
// THE DEFECT. The generic dispatch (emitVirtualGenericDispatch,
// src/codegen/LlvmBackend_Calls2.cpp) enumerates the candidate classes whose
// instances can reach the call and builds a per-candidate SPECIALIZATION of
// the override. The candidate scan walked the base chain by DECLARATION
// (`isSubclassOf`), so `E2` — whose base clause pins `VB<S>` — was taken as a
// candidate of a `VB<R>` receiver: it is not one (a `VB<S>` is not a
// `VB<R>`), and it can never be that receiver's dynamic type.
//
// The candidate's specialization was then built with the CALL SITE's argument
// types while its BODY was compiled under the CANDIDATE's own substitution,
// so the two disagreed: E2's `override M(x: S?)` was specialized at the call
// site `VB<R>` with the bare `%record.R` the call passed, while the body read
// the carrier `{ i8, %record.S }`. The leaf's null test therefore read the
// RECORD's first field (the record's own `string` slot) as the carrier's
// `hasValue` tag:
//
//     %has.val8 = extractvalue %record.R %6, 0
//     %has.val  = icmp ne ptr %has.val8, i8 0
//
// and the AOT verifier rejected the whole module ("Both operands to ICmp
// instruction are not of the same type!" → "bezelc: codegen error: IR
// verification failed (malformed IR emitted; see report above)"). The SAME
// family with ONE payload type compiled, because there the candidate's
// carrier IS the call site's carrier.
//
// THE FIX (src/codegen/LlvmBackend_Calls2.cpp). `deriveDescendantGenericSubst`
// — the function that decides whether a candidate class can be the receiver's
// dynamic type — now also compares a base clause's CONCRETE type argument
// against the RECEIVER'S STATIC TYPE's argument for the same position. A
// mismatch proves the candidate is not an instantiation of the receiver's
// static type, so it is not a candidate of that dispatch (the same
// `impossible` verdict #6301 already uses for the shape mismatch). Each
// leaf's null test then reads the carrier of ITS OWN payload type.
//
// ORACLE. `runAotChecked` (generated-code ASan + LSan) for ALL THREE rows:
// every one of the three programs is MEASURED LeakSanitizer-clean (each run
// under `--sanitize=address` with `ASAN_OPTIONS=detect_leaks=1:exitcode=23`
// exits 0, with no report). Rows 1 and 2 do hold a `string` field — the field
// the pre-existing record-to-virtual-method leak (#10803) rides on — but
// these programs do not leak, so they use the STRICT oracle; the sibling
// #10796 rows, whose programs do leak for that reason, use the lenient one.
// Row 3's records are value-only.
//
// Cite: spec §12.1 (the override's parameter-nullability widening), §14.1
// (generic declarations and instantiation), §7.2 (nullable value types / the
// tagged nullable record), §28.9 (reclamation), v0.363. Related: #10796 (the
// vtable-side twin), #6301 (the shape mismatch this shares a verdict with).

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAotChecked
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;
using bezel::test::aot_detail::hasSanitizerReport;

namespace {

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code, it printed EXACTLY the expected
// output, and no AddressSanitizer report fired.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(diagnosticText(r)));
}

}  // namespace

// THE ISSUE'S OWN REPRO (the reviewer's probe p17, rev-m105 §6.3): ONE
// generic family `VB<T>` with TWO leaves, `E1<U>: VB<R>` and `E2<U>: VB<S>`,
// each widening the parameter to its OWN nullable record payload. Both
// receivers are BASE-typed (`VB<R>` / `VB<S>`), so both calls go through the
// generic dispatch.
//
// FAIL-WITHOUT (base r30-c1): the module fails LLVM's verifier — "Both
// operands to ICmp instruction are not of the same type! %has.val = icmp ne
// ptr %has.val8, i8 0" → "IR verification failed (malformed IR emitted)" —
// so the program does not compile at all.
//
// PASS-WITH: "e1r1" and "e2s2" — each leaf's widened body ran, with its own
// record's own field (E1 reads R's Name, E2 reads S's Tag). A leaf that ran
// the OTHER leaf's body, or read the other record's carrier, would print
// something else.
BEZEL_TEST(generic_family_two_nullable_record_payloads_10813,
           two_leaves_different_nullable_record_payloads_dispatch_12_1_14_1) {
    ranAndPrinted(runAotChecked(R"(
module M;
record R(Name: string, N: int);
record S(Tag: string, K: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E1<U>: VB<R>
  public constructor() end constructor;
  public override method M(x: R?): string
    if x = null then return "e1null"; end if;
    return "e1" + x!.Name;
  end M;
end E1;
public class E2<U>: VB<S>
  public constructor() end constructor;
  public override method M(x: S?): string
    if x = null then return "e2null"; end if;
    return "e2" + x!.Tag;
  end M;
end E2;
public class Program
  public static method Main(): int
    var b1: VB<R> := new E1<int>();
    var b2: VB<S> := new E2<int>();
    var r := new R("r1", 1);
    var s := new S("s2", 2);
    Console.WriteLine(b1.M(r));
    Console.WriteLine(b2.M(s));
    return 0;
  end Main;
end Program;
)"), "e1r1\ne2s2\n");
}

// THE VALUES, PRESENT AND ABSENT. Each leaf's null test must read the carrier
// of ITS OWN payload type: the ABSENT case reaches the leaf's own
// `x = null` arm ("e1null" / "e2null"), and the PRESENT case reads the
// leaf's own record's field.
//
// The ABSENT value cannot be passed through the BASE-typed receiver — the
// base declares `M(x: T)` with `T` = the record, and §7 refuses a nullable
// argument at a non-nullable parameter — so it is passed to the leaf's own
// (widened) member, exactly as the sibling #10796 row does.
//
// FAIL-WITHOUT: the same IR verification failure as the row above.
//
// PASS-WITH: e1r1, e2s2 (through the base), e1null, e1r1, e2null, e2s2.
BEZEL_TEST(generic_family_two_nullable_record_payloads_10813,
           present_and_absent_values_through_each_leaf_own_carrier_12_1_7_2) {
    ranAndPrinted(runAotChecked(R"(
module M;
record R(Name: string, N: int);
record S(Tag: string, K: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E1<U>: VB<R>
  public constructor() end constructor;
  public override method M(x: R?): string
    if x = null then return "e1null"; end if;
    return "e1" + x!.Name;
  end M;
end E1;
public class E2<U>: VB<S>
  public constructor() end constructor;
  public override method M(x: S?): string
    if x = null then return "e2null"; end if;
    return "e2" + x!.Tag;
  end M;
end E2;
public class Program
  public static method Main(): int
    var b1: VB<R> := new E1<int>();
    var b2: VB<S> := new E2<int>();
    var e1 := new E1<int>();
    var e2 := new E2<int>();
    var r := new R("r1", 1);
    var s := new S("s2", 2);
    Console.WriteLine(b1.M(r));
    Console.WriteLine(b2.M(s));
    Console.WriteLine(e1.M(null));
    Console.WriteLine(e1.M(r));
    Console.WriteLine(e2.M(null));
    Console.WriteLine(e2.M(s));
    return 0;
  end Main;
end Program;
)"), "e1r1\ne2s2\ne1null\ne1r1\ne2null\ne2s2\n");
}

// THE SAME SHAPE, 200 ITERATIONS, LEAK-CLEAN. The records hold only VALUE
// fields (`N: int` / `K: int`), so no runtime-managed value rides along and
// the program is LeakSanitizer-clean: this row runs the STRICT oracle
// (`runAotChecked`: generated-code ASan + LSan) over 200 iterations, so the
// fix's own generated code is checked for memory errors and for reclamation.
//
// FAIL-WITHOUT: the same IR verification failure (the payload is `%record.R`
// / `%record.S`, not the erased `i32` placeholder, whatever the record
// holds).
//
// PASS-WITH: 1200 — each leaf answers "e10" / "e20" (3 characters each) for
// the 200 iterations.
BEZEL_TEST(generic_family_two_nullable_record_payloads_10813,
           two_leaves_different_payloads_are_leak_clean_12_1_14_1_28_9) {
    ranAndPrinted(runAotChecked(R"(
module M;
record R(N: int);
record S(K: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E1<U>: VB<R>
  public constructor() end constructor;
  public override method M(x: R?): string
    if x = null then return "e1null"; end if;
    return "e1" + x!.N.ToString();
  end M;
end E1;
public class E2<U>: VB<S>
  public constructor() end constructor;
  public override method M(x: S?): string
    if x = null then return "e2null"; end if;
    return "e2" + x!.K.ToString();
  end M;
end E2;
public class Program
  public static method Main(): int
    var i := 0;
    var n := 0;
    var r: R := default(R);
    var s: S := default(S);
    while i < 200 do
      var b1: VB<R> := new E1<int>();
      var b2: VB<S> := new E2<int>();
      n := n + b1.M(r).Length + b2.M(s).Length;
      i := i + 1;
    end while;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)"), "1200\n");
}
