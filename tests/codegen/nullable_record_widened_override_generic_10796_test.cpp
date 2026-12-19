// Regression test for issue #10796 — a §12.1 WIDENED override that takes a
// nullable RECORD parameter (`R?`) reached through a GENERIC class's virtual
// dispatch made bezelc emit MALFORMED IR, so the whole module failed LLVM's
// verifier and the program never compiled.
//
// THE RULE (§12.1, v0.363): "an override may declare a parameter as `T?`
// where the overridden member declares `T`". The generic base declares
// `M(x: T)`; the derived generic class narrows its base's type argument to a
// CONCRETE record (`class E<U>: VB<R>`) and widens the parameter to `R?`.
// That is a legal §12.1 widening, and the dispatch must run the derived body
// with the record's own value (§7.2's nullable record: the tag distinguishes
// null from any record value).
//
// THE DEFECT. The vtable slot's ABI for a widened VALUE-typed parameter is
// the family's UNIFORM (boxed) form, computed from the ROOT declaration —
// the introducing member — by `uniformVtableFnType`
// (src/codegen/LlvmBackend_Setup.cpp). For a GENERIC root that parameter
// type is the ERASED type parameter, whose placeholder is `i32`, so the
// uniform parameter is the tagged struct `{ i8, i32 }`. The leaf — the
// override in `E<U>: VB<R>` — compiles against the CONCRETE type, so its own
// parameter is `{ i8, %record.R }`. `ensureVtableWideningThunk` bridged the
// two by UNBOXING (extracting the uniform struct's payload and forwarding the
// bare value), which is well-typed only when the uniform payload IS the
// leaf's parameter type. It is not: the thunk extracted an `i32` and passed
// it where `{ i8, %record.R }` was expected, so bezelc emitted
//
//     %vw.val = extractvalue { i8, i32 } %1, 1
//     { i8, %record.R }  %vw.ret = call ptr @"bz$M.E.1$M$R_3f_"(ptr %0, i32 %vw.val)
//
// and the verifier rejected the module with "Call parameter type does not
// match function signature!". MEASURED on r30-c1 (with #10784's fix
// 5e96a0225 applied): `bezelc: codegen error: IR verification failed
// (malformed IR emitted; see report above)`. The interface-side twin
// (`ensureNullableWideningThunk`, #1183 / §11.2) already declines this shape
// ("A thunk here would emit a malformed forwarding call ... Skip the thunk
// whenever any mismatch is not a nullable-value widening"); the vtable side
// did not.
//
// THE FIX (src/codegen/LlvmBackend_Setup.cpp). `ensureVtableWideningThunk`
// now emits its forwarding thunk only when that forwarding is WELL-TYPED —
// the uniform parameter is a nullable-value struct whose payload IS the leaf's
// parameter type, and the two functions agree on the return type — and
// otherwise declines (the vtable slot is an opaque `ptr`, so the slot holds
// the leaf's OWN function and the virtual call site types the call on its
// own). Every shape the old code emitted a WELL-TYPED thunk for is
// unchanged; only the malformed ones are declined.
//
// ORACLE. `runAotCheckedLenient` (generated-code ASan, LeakSanitizer OFF) for
// the rows whose program leaks for a PRE-EXISTING, SEPARATE reason — a
// record holding a `string`, passed to a VIRTUAL method, is not released at
// its scope end (the virtual-call path marks the record as transferred), so
// the issue's own repro leaks 199 records; see the handback's NEW-DEFECT
// material. `runAotChecked` (ASan + LSan) for the leak-clean row.
//
// Cite: spec §12.1 (the override's parameter-nullability widening), §7.2
// (nullable value types / the tagged nullable record), §14.1 (generic
// declarations and instantiation), §28.9 (reclamation), v0.363.
// Related: #1592 (the #12.1 value-typed widening thunk this one mirrors),
// #1183 (the interface-side twin that already declined the malformed shape),
// #10784 (the widened override of a generic class's virtual member).

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAotChecked / runAotCheckedLenient
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;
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

// THE ISSUE'S OWN REPRO (reviewer probe q09, rev-fx-10784): a generic base
// `VB<T>` whose derived generic class `E<U>: VB<R>` widens the parameter to
// the nullable record `R?`, reached through a BASE-typed receiver.
//
// FAIL-WITHOUT (base r30-c1, with #10784's fix 5e96a0225 applied): the
// module fails LLVM's verifier — "IR verification failed (malformed IR
// emitted; see report above)" — so the program does not compile at all.
//
// PASS-WITH: 845. The length sum counts which body ran: the derived body
// answers "d" + the record's Name (3, 4 or 5 characters for i < 10, < 100,
// < 1000) and the base body answers "base" (4), for 100 derived receivers
// (the even i) and 100 base receivers (the odd i).
//
// The program leaks 199 records under LeakSanitizer for a PRE-EXISTING,
// SEPARATE reason (a record holding a string, passed to a virtual method, is
// not released at its scope end), so this row runs with LeakSanitizer OFF
// (`runAotCheckedLenient`); the generated-code AddressSanitizer is still on.
BEZEL_TEST(nullable_record_widened_override_generic_10796,
           issue_repro_generic_record_nullable_argument_12_1_14_1) {
    ranAndPrinted(runAotCheckedLenient(R"(
module M;
record R(Name: string, N: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<R>
  public constructor() end constructor;
  public override method M(x: R?): string
    if x = null then return "dnull"; end if;
    return "d" + x!.Name;
  end M;
end E;
public class Program
  public static method Main(): int
    var i := 0;
    var n := 0;
    while i < 200 do
      var b: VB<R> := new VB<R>();
      if i mod 2 = 0 then b := new E<int>(); end if;
      var r := new R("n" + i.ToString(), i);
      n := n + b.M(r).Length;
      i := i + 1;
    end while;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)"), "845\n");
}

// THE VALUES, PRESENT AND ABSENT. The widened override receives the record
// with its own field values ("dnm/7" — the Name and the N), and the ABSENT
// case reaches the override's own `x = null` arm ("dnull"). The base-typed
// receiver still runs the base body ("base").
//
// FAIL-WITHOUT: the same IR verification failure as the row above.
//
// Same leak note as above (one record, leaked for the pre-existing reason),
// so LeakSanitizer is OFF here too.
BEZEL_TEST(nullable_record_widened_override_generic_10796,
           present_and_absent_record_values_through_the_widened_override_12_1_7_2) {
    ranAndPrinted(runAotCheckedLenient(R"(
module M;
record R(Name: string, N: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<R>
  public constructor() end constructor;
  public override method M(x: R?): string
    if x = null then return "dnull"; end if;
    return "d" + x!.Name + "/" + x!.N.ToString();
  end M;
end E;
public class Program
  public static method Main(): int
    var b: VB<R> := new VB<R>();
    var e: VB<R> := new E<int>();
    var r := new R("nm", 7);
    Console.WriteLine(b.M(r));
    Console.WriteLine(e.M(r));
    var e2 := new E<bool>();
    Console.WriteLine(e2.M(null));
    Console.WriteLine(e2.M(r));
    return 0;
  end Main;
end Program;
)"), "base\ndnm/7\ndnull\ndnm/7\n");
}

// THE SAME DEFECT, ONE LEVEL DEEPER: a THREE-LEVEL generic chain whose LEAF
// widens a CONCRETE record parameter over a generic root (`class VB<T>` /
// `class Mid<U>: VB<R>` / `class Leaf<W>: Mid<W>` with `override M(x: R?)`).
// The slot family's uniform ABI is computed from the ROOT — two levels above
// the widening — so the leaf's thunk was malformed here too.
//
// FAIL-WITHOUT: the same IR verification failure, with the leaf's own
// mangled name ("bz$M.Leaf.1$M$R_3f_").
//
// PASS-WITH: "leafnm" — the leaf's widened body runs for a base-typed
// receiver, with the record's own Name.
//
// Same leak note as the rows above (one record, leaked for the pre-existing
// reason), so LeakSanitizer is OFF here too.
BEZEL_TEST(nullable_record_widened_override_generic_10796,
           three_level_chain_leaf_widening_runs_12_1_14_1) {
    ranAndPrinted(runAotCheckedLenient(R"(
module M;
record R(Name: string, N: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class Mid<U>: VB<R>
  public constructor() end constructor;
end Mid;
public class Leaf<W>: Mid<W>
  public constructor() end constructor;
  public override method M(x: R?): string
    if x = null then return "dnull"; end if;
    return "leaf" + x!.Name;
  end M;
end Leaf;
public class Program
  public static method Main(): int
    var b: VB<R> := new Leaf<int>();
    var r := new R("nm", 1);
    Console.WriteLine(b.M(r));
    return 0;
  end Main;
end Program;
)"), "leafnm\n");
}

// THE SAME SHAPE, LEAK-CLEAN: a record whose fields are all VALUE fields
// (`N: int`), so no runtime-managed value rides along and the program is
// LeakSanitizer-clean. This row runs the STRICT oracle (`runAotChecked`:
// generated-code ASan + LSan) over 200 iterations, so the fix's own generated
// code is checked for memory errors and for reclamation.
//
// FAIL-WITHOUT: the same IR verification failure (the record's payload is
// `%record.R`, not the erased `i32` placeholder, whatever the record holds).
//
// PASS-WITH: 600 — the derived body answers "d0" (2 characters) for the 100
// derived receivers and the base body answers "base" (4) for the 100 base
// receivers.
BEZEL_TEST(nullable_record_widened_override_generic_10796,
           value_only_record_widened_override_is_leak_clean_12_1_14_1_28_9) {
    ranAndPrinted(runAotChecked(R"(
module M;
record R(N: int);
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<R>
  public constructor() end constructor;
  public override method M(x: R?): string
    if x = null then return "dnull"; end if;
    return "d" + x!.N.ToString();
  end M;
end E;
public class Program
  public static method Main(): int
    var i := 0;
    var n := 0;
    var r: R := default(R);
    while i < 200 do
      var b: VB<R> := new VB<R>();
      if i mod 2 = 0 then b := new E<int>(); end if;
      n := n + b.M(r).Length;
      i := i + 1;
    end while;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)"), "600\n");
}
