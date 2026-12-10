// Regression tests for issue #10497 — a generic class's `Array<T?>` FIELD
// stores the BARE `T` at the NULLABLE-CARRIER's stride, so the element reads
// back as garbage (`3` for a stored `42`) and the store overflows the stack
// under ASan.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §7.2 "Nullable value types" (v0.361): a nullable VALUE type is
//     carried by a TAGGED `{ hasValue; value }` representation — the tag
//     distinguishes `null` from every present value.
//   * spec §14.1 "Generic declarations" (v0.361): an instantiation is the
//     member obtained by substituting the type arguments, so the body that
//     runs at `H<int>` is the MONOMORPHIZED one and the element's shape is
//     fixed at the INSTANTIATION.
//   * spec §3.6 rule 2 (v0.361): a nullable form `V?` has the element
//     CATEGORY of `V` (nullability stripped) — so `T?` at `T = int` is the
//     nullable-VALUE form, and its slot is the carrier.
//   * spec §5.1 "Implicit conversions" (v0.361): "`T` implicitly converts to
//     `T?`" — so `ys![1] := v` with `v: T` stores the PRESENT carrier
//     `{ hasValue = 1, v }`.
//   * stdlib §4.4 (v0.361): `Array<T>`'s indexer-set stores the value in the
//     ELEMENT's own representation — the array "stores ... value-typed
//     elements directly" — and at the ELEMENT's stride, which for a
//     nullable-VALUE element is the carrier of §7.2.
//   * spec §15.1 "Inline arrays" (v0.361): the INLINE array `[N]T?` of the
//     repro's `xs` field is well-formed ("`[3]int?` is well-formed and denotes
//     an inline array of nullable int") and stores its element values inline —
//     the same carrier, at the inline array's own stride.
//
// THE DEFECT (MEASURED on the base, r30-c1 = 192b06c6c).
//
//   `Emitter::lowerCollectionIndexerSet` (src/codegen/LlvmBackend_Assign.cpp)
//   lifts the RIGHT-HAND SIDE into the carrier only when
//   `isNullableValueTy(elemTyRef)` — and that predicate is FALSE for a
//   NULLABLE BARE TYPE PARAMETER (`T?`): the parameter resolves to no known
//   value type until the active monomorphization binds it. The element type
//   of the `Array<T?>` field IS `T?`, so the lift was skipped, the value
//   stayed the bare `i32`, and the element slot was allocated from the
//   VALUE's type:
//
//       %2 = alloca i32, align 4
//       store i32 %60, ptr %2, align 4
//       call void @bz_array_set(ptr %74, i64 1, ptr %2, i64 8)   ; 8 bytes!
//
//   `bz_array_set` copies the ELEMENT size (8 = the `{ i8, i32 }` carrier)
//   out of that FOUR-byte stack slot: an ASan stack-buffer-overflow in
//   `memcpy`, and a slot whose first four bytes are the payload's bytes and
//   whose last four are stack garbage. The read-back then took the payload's
//   low byte as the `hasValue` tag and the garbage as the payload — `3` for a
//   stored `42`. At `T = double` the payload's low byte is 0, so the tag read
//   as "null" and the element came back `null`.
//
//   The element SIZE was right everywhere (the array is allocated
//   `bz_array_alloc_count_n(i64 8, i64 3)` and the indexer-get loads the
//   `{ i8, i32 }` carrier): only the STORE's slot representation was wrong.
//
// THE FIX.
//
//   The element's nullable-VALUE type is resolved through the ACTIVE
//   monomorphization BEFORE the carrier test (#568's
//   `nullableTypeParamConcrete`, which KEEPS the `?` — plain
//   `resolveTypeParamRef` drops it, and the carrier needs it), so the store
//   lifts the value into the SAME carrier the element size and the
//   indexer-get load already use at this instantiation. ONE resolver
//   (`nullableElemValueType`) now answers that question for the literal path,
//   the `.Add` path, the indexer-set path and the compound-assign path.
//
// Every row loops 200× (a one-shot run can hide a leak under the sanitizer's
// noise) and reads the DATA the fix builds, so no row can pass on a constant.

#include "support/aot_support.hpp"  // runAot / runAotChecked — AOT + ASan/LSan
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// ROW 1 — THE ISSUE'S OWN REPRO, verbatim (single module), looped 200×.
//
// Base: the fourth line printed `3` (the stored `42` came back as garbage),
// and under ASan the store overflowed the stack in `memcpy`.
// Fixed: "33 42 True 42 True 21 5 42 42 True" per iteration.
const std::string kIssueRepro =
    "module M10497; "
    "public interface IV "
    "  method Sum(): int; "
    "end IV; "
    "public class H<T>: IV "
    "  public pre: int := 7; "
    "  public xs: [2]T?; "
    "  public post: int := 21; "
    "  public owned ys: Array<T?>?; "
    "  public last: int := 5; "
    "  public constructor(v: T) "
    "    xs[0] := v; "
    "    xs[1] := null; "
    "    ys := new Array<T?>(3, null); "
    "    ys![1] := v; "
    "  end constructor; "
    "  public method Sum(): int return pre + post + last; end Sum; "
    "  public method X0(): T? return xs[0]; end X0; "
    "  public method X1(): T? return xs[1]; end X1; "
    "  public method Y1(): T? return ys![1]; end Y1; "
    "  public method Y0(): T? return ys![0]; end Y0; "
    "  public method Put(i: int, v: T?) xs[i] := v; end Put; "
    "  public method Pass(v: T?): T? return v; end Pass; "
    "end H; "
    "public class M "
    "  public static method Main(): int "
    "    for var i in 0..<200 do "
    "      using var h := new H<int>(42); "
    "      var d: IV := h; "
    "      Console.WriteLine(d.Sum()); "
    "      Console.WriteLine(h.X0()!); "
    "      Console.WriteLine(h.X1() = null); "
    "      Console.WriteLine(h.Y1()!); "
    "      Console.WriteLine(h.Y0() = null); "
    "      Console.WriteLine(h.post); "
    "      Console.WriteLine(h.last); "
    "      h.Put(1, 42); "
    "      Console.WriteLine(h.X1()!); "
    "      Console.WriteLine(h.Pass(42)!); "
    "      Console.WriteLine(h.Pass(null) = null); "
    "    end for; "
    "    return 0; "
    "  end Main; "
    "end M;";

// ROW 2 — the SAME generic class at SEVEN instantiations, so the carrier's
// PAYLOAD width is exercised: `int` (i32), `long` (i64), `double` (f64),
// `bool` (i1), a RECORD (a struct payload), `string` and a CLASS (a nullable
// REFERENCE — a plain pointer, no carrier).
//
// The `Array<T?>` field is the same declaration in every instantiation; only
// `T` changes, so a carrier decision taken from the DECLARATION's placeholder
// (rather than from the instantiation) shows up here.
//
// Base: `int` read back `3`, `long` read back a garbage 64-bit value,
// `double` read back `null` (its payload's low byte is 0, so the tag said
// "null") and the program ABORTED with a NullReferenceException.
// Fixed: "42 42 4.5 True 7 abc 9" per iteration.
//
// NOTE: this row builds the array with `new Array<T?>()` + `.Add(null)` rather
// than the `new Array<T?>(3, null)` fill of row 1. The FILL of a nullable-VALUE
// element is a PRE-EXISTING, generic-INDEPENDENT defect (the `null` fill value
// is stored as a bare null POINTER into the carrier slot, which overflows the
// stack for the two-byte `bool?` carrier); it is filed separately. This row
// keeps the shape that isolates the FIX, so it can also run under the ASan/LSan
// net below without tripping over that other defect.
const std::string kInstantiationMatrix =
    "module M10497Matrix; "
    "public record R "
    "  public a: int; "
    "  public constructor(a: int) this.a := a; end constructor; "
    "  public method Equals(other: R): bool => a = other.a; "
    "  public method GetHashCode(): int => a; "
    "  public static method operator =(x: R, y: R): bool => x.a = y.a; "
    "  public static method operator <>(x: R, y: R): bool => x.a <> y.a; "
    "end R; "
    "public class C "
    "  public k: int; "
    "  public constructor(k: int) this.k := k; end constructor; "
    "end C; "
    "public class H<T> "
    "  public owned ys: Array<T?>?; "
    "  public constructor(v: T) "
    "    ys := new Array<T?>(); "
    "    ys!.Add(null); "
    "    ys![0] := v; "
    "  end constructor; "
    "  public method Y0(): T? return ys![0]; end Y0; "
    "end H; "
    "public class M "
    "  public static method Main(): int "
    "    for var i in 0..<200 do "
    "      using var hi := new H<int>(42); "
    "      Console.WriteLine(hi.Y0()!); "
    "      using var hl := new H<long>(42); "
    "      Console.WriteLine(hl.Y0()!); "
    "      using var hd := new H<double>(4.5); "
    "      Console.WriteLine(hd.Y0()!); "
    "      using var hb := new H<bool>(true); "
    "      Console.WriteLine(hb.Y0()!); "
    "      using var hr := new H<R>(new R(7)); "
    "      Console.WriteLine(hr.Y0()!.a); "
    "      using var hs := new H<string>(\"abc\"); "
    "      Console.WriteLine(hs.Y0()!); "
    "      using var hc := new H<C>(new C(9)); "
    "      Console.WriteLine(hc.Y0()!.k); "
    "    end for; "
    "    return 0; "
    "  end Main; "
    "end M;";

// The expected stdout of a 200× loop that prints `line` each time.
std::string repeated(const std::string& line, int times) {
    std::string out;
    for (int i = 0; i < times; ++i) out += line;
    return out;
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the EXACT expected output, and the runtime's
// §28.9 over-release check did not fire.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO, looped 200×.
//
// Base: the fourth line printed `3` (the stored `42` came back as garbage).
// Fixed: "33 42 True 42 True 21 5 42 42 True" per iteration.
// ===========================================================================
BEZEL_TEST(generic_nullable_array_field_10497,
           the_issue_repro_reads_the_stored_value) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0,
                repeated("33\n42\nTrue\n42\nTrue\n21\n5\n42\n42\nTrue\n", 200));
}

// The same run under the house's ASan/LSan memory net: the `Array<T?>` field
// is freshly allocated on every iteration (and the carrier is stored into its
// element slot), so this row is what catches the stack-buffer-overflow the
// bare-`T` slot produced, and a leak of the array.
BEZEL_TEST(generic_nullable_array_field_10497,
           the_issue_repro_reads_the_stored_value_no_leak) {
    JitResult r = runAotChecked(kIssueRepro);
    didNotCrash(r, 0,
                repeated("33\n42\nTrue\n42\nTrue\n21\n5\n42\n42\nTrue\n", 200));
}

// ===========================================================================
// ROW 2 — the SAME declaration at SEVEN instantiations (the carrier's payload
// width is the instantiation's).
//
// Base: `int` read back `3`, `long` a garbage 64-bit value, `double` read
// back `null` and the program ABORTED (NullReferenceException).
// Fixed: "42 42 4.5 True 7 abc 9" per iteration.
// ===========================================================================
BEZEL_TEST(generic_nullable_array_field_10497,
           every_instantiation_reads_back_the_stored_value) {
    JitResult r = runAot(kInstantiationMatrix);
    didNotCrash(r, 0, repeated("42\n42\n4.5\nTrue\n7\nabc\n9\n", 200));
}

// The same matrix under the house's ASan/LSan memory net: seven arrays are
// freshly allocated on every iteration, so this row is what catches the
// stack-buffer-overflow the bare-`T` slot produced at every value-type
// instantiation, and a leak of any of the seven.
BEZEL_TEST(generic_nullable_array_field_10497,
           every_instantiation_reads_back_the_stored_value_no_leak) {
    JitResult r = runAotChecked(kInstantiationMatrix);
    didNotCrash(r, 0, repeated("42\n42\n4.5\nTrue\n7\nabc\n9\n", 200));
}
