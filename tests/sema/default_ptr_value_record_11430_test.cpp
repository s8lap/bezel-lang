// fix #11430 (§17.11 / §32.12 / stdlib §10.5, v0.377): the DEFAULTABILITY
// authority misclassified `Ptr<T>` as a REFERENCE type, so `default(Ptr<int>)`
// — a value type with NO declared field — was refused as "a non-nullable
// reference type".
//
// THE RULE. §32.12 (v0.377), QUOTED: "`Ptr<T>` is a typed foreign address: a
// compiler-intrinsic value record in the explicitly-imported `System.Interop`
// module (declaration surface: stdlib §10.5), with representation identical
// to `IntPtr`." stdlib §10.5 declares it as `public record Ptr<T>` — a RECORD,
// with NO declared field (its members are the static `Zero`, the static
// `FromIntPtr`, the instance `Add` / `Subtract` and the `=`/`<>` operators).
//
// §17.11 (v0.377), the defaultable row, QUOTED: "every non-nullable value
// type whose components are recursively defaultable — the primitives, the
// unit type, an enum declaring a zero-valued constant, a record all of whose
// declared fields are defaultable and which is neither constructor-only
// (§9.9) nor `Range<T>`, an inline array whose element type is defaultable".
// A record with NO declared field has no non-defaultable component, so
// `Ptr<T>` is DEFAULTABLE — and its zero value is the null pointer
// (`Ptr<T>.Zero`, stdlib §10.5: "the null pointer, like IntPtr.Zero"), the
// same zero `IntPtr` has (stdlib §10.0; `default(IntPtr)` is accepted today
// and is pinned by tests/lit/builtin_closed_ctor_surface_accept_2994.bzl).
//
// THE DEFECT (measured on the base). `default(Ptr<int>)` was REFUSED:
//
//   `default(T)` is a compile error for a non-nullable reference type (a
//   class, interface, `string`, or function type) — it has no well-defined
//   zero value; write `default(T?)` for the nullable counterpart where
//   applicable (§17.11)
//
// WHY. The compiler models `Ptr<T>` with a synthetic CLASS symbol
// (`SemaContext::builtinClassSym("Ptr")` — TypeResolution_Names.cpp pins the
// declaration at every `Ptr<T>` site so the identity-based builtin
// predicates see it), and that symbol carries `isValueBuiltin = false` — the
// flag `builtinClassSym` sets only for the seven SCALAR value builtins
// (`DateTime`, `TimeSpan`, `Guid`, `CancellationToken`, `Range`, `DateOnly`,
// `TimeOnly`). So the defaultability authority's declaration-keyed arm read
// `Ptr<T>` as a REFERENCE type. The house's OWN discriminator
// (`sema::isBuiltinValueTypeRef`, sema/SemaContext.hpp) already answers
// "yes, `Ptr<T>` is a value type" — by `isStdlibValueRecordBuiltinName`
// (#11328's set: `DictionaryEntry<K, V>`, `ExceptionInfo`, `JsonOptions`,
// `Ptr`).
//
// THE FIX. The authority's declaration-keyed arm now decides `Ptr<T>` by
// that fact (src/sema/TypeResolution_Checks.cpp, `typeHasNoDefaultWalk`):
// `Ptr<T>` is a value record with an EMPTY field set, so it is defaultable.
//
// WHY IT IS NOT THE WHOLE `isStdlibValueRecordBuiltinName` SET: the other
// three names in it DECLARE FIELDS, so their defaultability is decided by
// those fields — `ExceptionInfo` (spec §31.4) declares three non-nullable
// `string` fields and `JsonOptions` (stdlib §2.15) declares five value
// fields, and `DictionaryEntry<K, V>` (stdlib §4.8) declares `Key: K` and
// `Value: V`, so its defaultability is instantiation-dependent. All three
// reach the authority as DECLARATION-LESS builtins, where its own
// null-declaration arm already decides them by name. `Ptr<T>` is the one
// whose declared field set is EMPTY.
//
// RED without the fix: the base refused `default(Ptr<int>)` with the
// "non-nullable reference type" message above.

#include "support/aot_support.hpp"  // runAot
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// `default(Ptr<int>)` — the value type with no declared field. The program
// prints "ok" when it reaches the end of Main, so a row that asserts
// `stdoutText == "ok\n"` is asserting that the program RAN.
const char* kPtrDefault =
    "module M; import System; import System.Interop; "
    "public class Program "
    "  public static method Main(): int "
    "    var p := default(Ptr<int>); "
    "    Console.WriteLine(\"ok\"); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

}  // namespace

// =====================================================================
// fix #11430 / §17.11 / §32.12 — `Ptr<T>` is a value record with no
// declared field, so `default(Ptr<int>)` is defined
// =====================================================================

BEZEL_TEST(default_ptr_value_record_11430,
           default_ptr_is_accepted_spec_17_11_32_12) {
    auto r = runAot(kPtrDefault);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "ok\n");
}
