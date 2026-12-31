// Regression test for issue #10812 — a §11.2 / §12.1 WIDENED parameter of a
// GENERIC INTERFACE's witness (`interface IHas<T>` with `method M(x: T)`,
// implemented by `override M(x: R?)`) made bezelc emit MALFORMED IR, so the
// whole module failed LLVM's verifier and the program never compiled.
//
// THE RULE (§11.2 rule 1 / §12.1, v0.363): an interface implementation (like
// an override) may declare a parameter as `T?` where the interface declares
// `T` — "an implementation may declare a parameter as `T?` where the
// interface requires `T` (the implementation accepts more inputs than the
// interface promises to pass)". The interface here is GENERIC, so its
// parameter type `T` is substituted with the implementing class's argument
// (§11.2 *Generic members*: "The interface's substitution maps each of the
// interface's type parameters to the implementing type's argument") — the
// CONCRETE record `R`. The witness widens it to `R?`, and the dispatch
// through the interface must run the witness's body with the record's own
// value (§7.2's nullable record: the tag distinguishes null from any record
// value).
//
// THE MARKER (fix #10934, §11.2 / §12.1, v0.377): the class `E<U>` that
// lists ONLY the interface (`E<U>: IHas<R>`, and `E<U>: IHas<R>, IHas<Big>`)
// has no base class, so the `override` on its witness matched no virtual
// member of a base class — "On a class, a member that implements an interface
// member is marked `override` only where it also overrides a virtual member
// of a base class. An interface is not a base class" (§11.2). Those rows
// spell the witness `public method M(x: …)`. The rows whose class extends
// `VB<R>` — whose `virtual method M` the witness DOES override — keep the
// marker, which is what §11.2's "only where" admits.
//
// THE DEFECT. The itable slot's function pointer is called through an opaque
// `ptr`, and the CALL SITE types the call with the interface's (instantiated)
// types — it rebuilds the call type from the ACTUAL argument types (fix
// #1183). `ensureNullableWideningThunk` (src/codegen/LlvmBackend_Setup.cpp)
// built the converting thunk with `methodFnType(ifaceMs)`, which for a
// GENERIC interface is the ERASED signature (the `i32` placeholder for `T`).
// The thunk then boxed that placeholder into the CONCRETE carrier of the
// witness's widened parameter:
//
//     %2 = insertvalue { i8, %record.R } { i8 1, %record.R undef }, i32 %1, 1
//
// — malformed IR ("Invalid InsertValueInst operands!"), so the verifier
// rejected the module and the program never compiled. MEASURED on r30-c1
// (with #10796's fix 2efa1a9a5 applied): `bezelc: codegen error: IR
// verification failed (malformed IR emitted; see report above)`. The
// vtable-side twin of this defect is #10796.
//
// THE FIX (src/codegen/LlvmBackend_Setup.cpp).
//
//   * `ensureNullableWideningThunk` now builds the thunk with the interface
//     method's INSTANTIATED signature — the interface's type parameters bound
//     to the arguments the implementing class reaches the interface at — and
//     only where that signature PROVES the forwarding well-typed (every
//     widened parameter's carrier payload IS the instantiated parameter type,
//     and the two functions agree on the return type, §12.1: "Return types
//     must still match exactly"). Otherwise the ERASED signature is kept, so
//     no shape that compiled before compiles differently.
//   * The SPECIALIZED itable of a generic class (the per-instantiation itab
//     the runtime actually reaches) installed the witness's own body, whose
//     ABI is the WIDENED one ({i8,T}), where the call site passes the
//     interface's NARROW value — an ABI mismatch that read the carrier's tag
//     out of the value's first bytes (a SEGV). It now installs the same
//     converting thunk the shared itab installs — over the PER-INSTANTIATION
//     body (the template body's `this` GEP offsets are computed against the
//     TEMPLATE struct, §14.1's erased layout, so a thunk over it would read
//     the wrong fields of a generic class whose field types depend on the
//     type argument).
//
// ORACLE. `runAotCheckedLenient` (generated-code ASan, LeakSanitizer OFF) for
// the rows whose program leaks for a PRE-EXISTING, SEPARATE reason — a record
// holding a `string`, passed to a DISPATCHED method, is not released at its
// scope end (the same defect the virtual-call path has, #10803); a
// NON-widened interface call with the same record leaks EXACTLY the same
// amount, so the leak is not this fix's. `runAotChecked` (ASan + LSan) for
// the leak-clean row.
//
// Cite: spec §11.2 (interface declaration — the nullability widening and the
// generic substitution), §12.1 (the override's parameter-nullability
// widening), §7.2 (nullable value types / the tagged nullable record),
// §14.1 (generic declarations and instantiation), §28.9 (reclamation),
// v0.363. Related: #10796 (the vtable-side twin, fixed in 2efa1a9a5),
// #1183 (the interface-side widening thunk), #1592 (the §12.1 value-typed
// widening thunk), #10803 (the pre-existing record-to-dispatched-method leak).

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

// THE ISSUE'S OWN REPRO: a GENERIC interface whose witness widens the
// parameter to the nullable record, dispatched through the INTERFACE.
//
// FAIL-WITHOUT (base r30-c1, with #10796's fix 2efa1a9a5 applied): the module
// fails LLVM's verifier — "Invalid InsertValueInst operands!" / "IR
// verification failed (malformed IR emitted; see report above)" — so the
// program does not compile at all.
//
// PASS-WITH: 890. The length sum counts which body ran: the witness's body
// answers "d" + the record's Name (3, 4 or 5 characters for i < 10, < 100,
// < 1000) for the 200 interface-typed receivers.
//
// The program leaks the record under LeakSanitizer for a PRE-EXISTING,
// SEPARATE reason (a record holding a string, passed to a DISPATCHED method,
// is not released at its scope end — the same defect the virtual-call path
// has, #10803; a NON-widened interface call with the same record leaks
// exactly the same amount), so this row runs with LeakSanitizer OFF
// (`runAotCheckedLenient`); the generated-code AddressSanitizer is still on.
BEZEL_TEST(generic_interface_widened_nullable_record_10812,
           issue_repro_generic_interface_record_nullable_argument_11_2_12_1_14_1) {
    ranAndPrinted(runAotCheckedLenient(R"(
module M;
public record R(Name: string, N: int);
public interface IHas<T>
  method M(x: T): string;
end IHas;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<R>, IHas<R>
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
      var g: IHas<R> := new E<int>();
      var r := new R("n" + i.ToString(), i);
      n := n + g.M(r).Length;
      i := i + 1;
    end while;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)"), "890\n");
}

// THE VALUES, PRESENT AND ABSENT. The interface-typed receiver runs the
// witness's body with the record's OWN fields ("dnm/7"), the base-typed
// receiver still runs the base body ("base"), and the ABSENT case reaches
// the witness's own `x = null` arm ("dnull").
//
// The absent value is NOT admissible through the INTERFACE: the interface
// declares `M(x: T)` — substituted at `T := R`, a NON-nullable record — so
// §11.2's rule 1 admits only a present value there ("the interface promises
// to pass" a `T`, and `T` is `R`). The absent case is therefore reached
// through the CLASS (the virtual-call path), which is the same witness body.
//
// FAIL-WITHOUT: the same IR verification failure as the row above.
//
// Same leak note as above (one record, leaked for the pre-existing reason),
// so LeakSanitizer is OFF here too.
BEZEL_TEST(generic_interface_widened_nullable_record_10812,
           present_and_absent_values_through_the_interface_and_the_class_11_2_7_2) {
    ranAndPrinted(runAotCheckedLenient(R"(
module M;
public record R(Name: string, N: int);
public interface IHas<T>
  method M(x: T): string;
end IHas;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<R>, IHas<R>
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
    var ec: E<int> := new E<int>();
    var g: IHas<R> := new E<int>();
    var r := new R("nm", 7);
    Console.WriteLine(b.M(r));
    Console.WriteLine(e.M(r));
    Console.WriteLine(g.M(r));
    Console.WriteLine(ec.M(null));
    Console.WriteLine(ec.M(r));
    return 0;
  end Main;
end Program;
)"), "base\ndnm/7\ndnm/7\ndnull\ndnm/7\n");
}

// THE GENERIC CLASS'S OWN LAYOUT. The implementing class is GENERIC
// (`E<U>`) and one of its fields is sized by the type argument (`v: U`,
// instantiated with a 12-byte record), so the TEMPLATE layout (§14.1's
// erased `T` → `i32`) differs from this instantiation's layout: the field
// `tag` sits at a different offset in the two. The itable slot must
// therefore hold the PER-INSTANTIATION body (re-lowered under this
// instantiation's substitution), not the template body — and the widening
// thunk must forward to THAT body.
//
// MEASURED: a thunk over the TEMPLATE body read `tag` at the template's
// offset and answered "vvnm" (the bytes of the record that occupies that
// offset), while the very same witness reached through the CLASS — the
// specialized VTABLE slot, which holds the per-instantiation body —
// answered "tnm". The witness must not answer differently depending on
// whether it is reached through the interface or through the class.
//
// FAIL-WITHOUT (base r30-c1, with #10796's fix 2efa1a9a5 applied): the
// program does not compile at all — the same "Invalid InsertValueInst
// operands!" IR verification failure as the rows above.
//
// PASS-WITH: "t9" — the class's own `tag` ("t") and the record's field
// ("9"). LeakSanitizer-clean (no runtime-managed value rides along), so this
// row runs the STRICT oracle.
BEZEL_TEST(generic_interface_widened_nullable_record_10812,
           generic_class_layout_through_the_interface_14_1_12_1) {
    ranAndPrinted(runAotChecked(R"(
module M;
public record R(N: int);
record Big(A: int, B: int, C: int);
public interface IHas<T>
  method M(x: T): string;
end IHas;
public class E<U>: IHas<R>
  public v: U;
  public tag: string;
  public constructor(vv: U) v := vv; tag := "t"; end constructor;
  public method M(x: R?): string
    if x = null then return "dnull"; end if;
    return tag + x!.N.ToString();
  end M;
end E;
public class Program
  public static method Main(): int
    var g: IHas<R> := new E<Big>(new Big(1, 2, 3));
    var r := new R(9);
    Console.WriteLine(g.M(r));
    return 0;
  end Main;
end Program;
)"), "t9\n");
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
// PASS-WITH: 400 — the witness's body answers "d0" (2 characters) for the
// 200 interface-typed receivers.
BEZEL_TEST(generic_interface_widened_nullable_record_10812,
           value_only_record_through_the_interface_is_leak_clean_11_2_14_1_28_9) {
    ranAndPrinted(runAotChecked(R"(
module M;
public record R(N: int);
public interface IHas<T>
  method M(x: T): string;
end IHas;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class E<U>: VB<R>, IHas<R>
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
      var g: IHas<R> := new E<int>();
      n := n + g.M(r).Length;
      i := i + 1;
    end while;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)"), "400\n");
}

// ONE GENERIC INTERFACE AT TWO INSTANTIATIONS, WITH A WIDENED WITNESS — the
// `itab$…$spec0$inst<N>` shape. The generic class `E<U>` implements the SAME
// generic interface `IHas<T>` at TWO instantiations (`IHas<R>` and
// `IHas<Big>`), each with its own widened witness (`override M(x: R?)` and
// `override M(x: Big?)`), and both calls go through the INTERFACE.
//
// THE RULE. §11.2 rule 1 (v0.363): "An implementation may declare a
// parameter as `T?` where the interface requires `T`" — the implementation
// "accepts more inputs than the interface promises to pass". §11.2 *Generic
// members*: "The interface's substitution maps each of the interface's type
// parameters to the implementing type's argument", so at `IHas<Big>` the
// interface's parameter is the CONCRETE record `Big` and the witness's is
// `Big?`. §12.1: "Return types must still match exactly" — both witnesses
// return `string`.
//
// A class that reaches one interface at two or more instantiations gets one
// itable per instantiation (`itab$…$spec0$inst<N>`), and the RUNTIME reaches
// those tables, not the shared one (`bz_itable_lookup_inst` returns the
// instantiation-keyed entry). Each table's slot must therefore carry the
// INTERFACE's obligation ABI AT THAT INSTANTIATION; the witness's own body
// carries the IMPLEMENTATION's ABI (the tagged `{i8,T}` carrier), so the slot
// needs the CONVERTING THUNK.
//
// FAIL-WITHOUT (the tree this fix-forward lands on): the SECOND table's slot
// kept the widened-ABI body, so the call site passed the NARROW record where
// the callee read the WIDE carrier — the callee read the carrier's tag out of
// `Big.A` and the payload out of `Big.B`, and the program printed
// "tR9|tB6" where "tR9|tB5" is the answer. MEASURED on the pre-fix tree
// (`58f32cedc`): `tR9` / `tB6`, exit 0, no sanitizer report — a SILENTLY
// WRONG VALUE, not a crash. (On the base `r30-c1` the program does not
// compile at all: the malformed `insertvalue` of #10812's own shape.)
//
// PASS-WITH: "tR9" / "tB5" — the first call reads `R.N` (9) and the second
// reads `Big.A` (5). LeakSanitizer-clean (no runtime-managed value rides
// along), so this row runs the STRICT oracle.
BEZEL_TEST(generic_interface_widened_nullable_record_10812,
           two_instantiations_of_one_generic_interface_with_a_widened_witness_11_2_12_1_14_1) {
    ranAndPrinted(runAotChecked(R"(
module M;
public record R(N: int);
public record Big(A: int, B: int, C: int);
public interface IHas<T>
  method M(x: T): string;
end IHas;
public class E<U>: IHas<R>, IHas<Big>
  public v: U;
  public tag: string;
  public constructor(vv: U) v := vv; tag := "t"; end constructor;
  public method M(x: R?): string
    if x = null then return "dnull"; end if;
    return tag + "R" + x!.N.ToString();
  end M;
  public method M(x: Big?): string
    if x = null then return "dnull"; end if;
    return tag + "B" + x!.A.ToString();
  end M;
end E;
public class Program
  public static method Main(): int
    var g1: IHas<R> := new E<Big>(new Big(1, 2, 3));
    var g2: IHas<Big> := new E<Big>(new Big(1, 2, 3));
    var r := new R(9);
    var b := new Big(5, 6, 7);
    Console.WriteLine(g1.M(r));
    Console.WriteLine(g2.M(b));
    return 0;
  end Main;
end Program;
)"), "tR9\ntB5\n");
}
