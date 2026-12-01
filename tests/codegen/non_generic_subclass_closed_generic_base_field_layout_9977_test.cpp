// fix #9977 / §14.1 "Generic declarations" + §12.1 "Members are non-virtual
// by default" (the base's members, substituted at the derived class's base
// clause), v0.361.
//
// A NON-generic class `Mid: AbsG<string>` whose PROPERTY reads an inherited
// field declared AFTER a `T`-typed field of the generic base read that field
// at the ERASED layout's offset, not the closed instantiation's.
//
// The layout machinery keys type-parameter bindings by PARAMETER NAME in one
// flat map, and the field-read sites install the substitution that binds the
// generic ANCESTOR's parameters to the arguments the receiver's class supplies
// (`computeAncestorGenericSubst`, the shared #2840 helper). `implicitFieldAddr`
// — the bare-identifier read — recovered the ENCLOSING class from `methodFns_`,
// and `fieldAddr` — the qualified read — from the receiver's expression type.
// NEITHER answered for a PROPERTY/INDEXER ACCESSOR body: an accessor function
// has its own memo (`propAccessorFns_`) and is never in `methodFns_`, and
// `this` carries no expression type. So the substitution was
// never installed, `classStruct(AbsG)` fell to the ERASED `T -> i32` template
// layout, and the inherited field was read at the TEMPLATE's byte offset.
//
// MEASURED on the base (r30-c1), `BEZEL_DUMP_IR=1` on the issue's repro:
//
//     %class.AbsG        = type { ptr, i8, i32, i32 }   <- ERASED (T -> i32)
//     %"class.Mid$spec0" = type { ptr, i8, ptr, i32 }   <- the OBJECT's layout
//     %"class.AbsG$spec0" = type { ptr, i8, ptr, i32 }  <- the CLOSED base's
//
//   * `new Mid("p")` allocates `%"class.Mid$spec0"` — `_t` at byte 16, `_i` at
//     byte 24;
//   * `AbsG$MoveNext$spec` (the T = string specialisation the call site uses)
//     reads `_i` at byte 24 — the instantiation's offset;
//   * `bz$Mid$Current$propget` (Mid's property accessor) read `_i` at byte 16
//     — the TEMPLATE's offset, which is `_t`'s POINTER slot: the program
//     printed `m2459792` three times where `m1 m2 m3` was expected.
//
// The object was allocated at the right layout and the base's own method read
// the field at the right offset, so the defect is the READER's, not the
// allocator's — and it is a wrong ANSWER, not a crash: the field simply sat at
// a different byte offset in the object.
//
// Rows: the issue's literal repro (stdout), the same shape under the checked
// oracle with generated-code AddressSanitizer over 200 iterations (a wrong
// offset can also store into a neighbouring field — the `owned` field of the
// matrix row — so the leak/ASan leg is the oracle for the STORE side), and the
// field-kind matrix (int / string / class / double after the `T` field).
//
// per §14.1, §12.1 (v0.361)

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's literal repro: a generic base with a `T`-typed field and an
// `int` field AFTER it, and a NON-generic subclass whose property reads that
// inherited `int` field.
const char* kIssueRepro =
    "module Conf; "
    "public abstract class AbsG<T>: IEnumerator<string> "
    "  protected _t: T; "
    "  protected _i: int := 0; "
    "  public constructor(t: T) _t := t; end constructor; "
    "  public method MoveNext(): bool "
    "    _i := _i + 1; "
    "    return _i <= 3; "
    "  end MoveNext; "
    "  public abstract property Current: string; "
    "end AbsG; "
    "public class Mid: AbsG<string> "
    "  public constructor(t: string) base(t); end constructor; "
    "  public override property Current: string => \"m\" + _i.ToString(); "
    "end Mid; ";

// The field-kind matrix: a field of each kind (int / string / class / double)
// declared AFTER the `T`-typed field of the generic base, read by the
// non-generic subclass's property. The class-kind base holds an `owned` field,
// so the matrix row also exercises the STORE side of a wrong offset (the
// disposer of an `owned` base field) under generated-code AddressSanitizer.
const char* kMatrix =
    "module M; "
    "public class Box public tag: int := 7; end Box; "
    "public abstract class GInt<T> "
    "  protected _t: T; "
    "  protected _v: int := 42; "
    "  public constructor(t: T) _t := t; end constructor; "
    "end GInt; "
    "public class MInt: GInt<string> "
    "  public constructor(t: string) base(t); end constructor; "
    "  public property V: string => \"i\" + _v.ToString(); "
    "  public method B(): int => base._v; "
    "end MInt; "
    "public abstract class GStr<T> "
    "  protected _t: T; "
    "  protected _v: string := \"abc\"; "
    "  public constructor(t: T) _t := t; end constructor; "
    "end GStr; "
    "public class MStr: GStr<string> "
    "  public constructor(t: string) base(t); end constructor; "
    "  public property V: string => \"s\" + _v; "
    "end MStr; "
    "public abstract class GCls<T> "
    "  protected _t: T; "
    "  protected owned _v: Box? := null; "
    "  public constructor(t: T) _t := t; _v := new Box(); end constructor; "
    "end GCls; "
    "public class MCls: GCls<string> "
    "  public constructor(t: string) base(t); end constructor; "
    "  public property V: string => \"c\" + _v!.tag.ToString(); "
    "end MCls; "
    "public abstract class GDbl<T> "
    "  protected _t: T; "
    "  protected _v: double := 2.5; "
    "  public constructor(t: T) _t := t; end constructor; "
    "end GDbl; "
    "public class MDbl: GDbl<string> "
    "  public constructor(t: string) base(t); end constructor; "
    "  public property V: string => \"d\" + (if _v = 2.5 then \"2.5\" else \"no\"); "
    "end MDbl; ";

}  // namespace

// ===========================================================================
// The issue's literal repro. The property's body reads the inherited `int`
// field, which sits AFTER the `T`-typed field of the generic base: at the
// ERASED layout's offset the read lands on `_t`'s pointer slot and prints that
// pointer's low half as an int.
// ===========================================================================
BEZEL_TEST(non_generic_subclass_closed_generic_base_layout_9977,
           issue_repro_property_reads_inherited_field_after_t) {
    auto r = runAot(
        std::string(kIssueRepro) +
        "public class Program "
        "  public static method Main() "
        "    using var m := new Mid(\"p\"); "
        "    while m.MoveNext() do Console.WriteLine(m.Current); end while; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "m1\nm2\nm3\n");
}

// ===========================================================================
// The same shape under the checked oracle — generated-code AddressSanitizer
// plus the leak check — over 200 iterations, so a wrong offset that STORES
// into a neighbouring field cannot hide in the sanitizer's noise. The value is
// compared, not merely counted: the wrong offset yields a value that is none
// of the three, and the `else` arm scores it 1000 against the expected 111.
// ===========================================================================
BEZEL_TEST(non_generic_subclass_closed_generic_base_layout_9977,
           issue_repro_checked_asan_200x_iterations) {
    auto r = runAotChecked(
        std::string(kIssueRepro) +
        "public class Program "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 1..200 do "
        "      using var m := new Mid(\"p\"); "
        "      while m.MoveNext() do "
        "        if m.Current = \"m1\" then acc := acc + 1; "
        "        elif m.Current = \"m2\" then acc := acc + 10; "
        "        elif m.Current = \"m3\" then acc := acc + 100; "
        "        else acc := acc + 1000; "
        "        end if; "
        "      end while; "
        "    end for; "
        "    return acc - 22200; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    // per iteration 1 + 10 + 100 = 111; 200 iterations = 22200.
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}

// ===========================================================================
// The field-kind matrix: a field of each kind (int / string / class / double)
// declared AFTER the `T`-typed field of the generic base, read by the
// non-generic subclass's property. The kinds differ in WIDTH (int is 4 bytes,
// the others 8) and in LOAD TYPE (a pointer, a double), so a read at the
// ERASED offset is wrong in a different way for each — the int row reads a
// pointer's low half, the string row reads the `_t` slot itself, the class row
// reads a null pointer, and the double row compares garbage against 2.5.
//
// The int row also reads the same field through the `base` keyword
// (`base._v`), the OTHER reader of an inherited field with no static type —
// measured broken on the base as well (`base._i` GEP'd the ERASED
// `%class.AbsG`).
//
// The class-kind base holds an `owned` field, so this row is also the leg that
// watches the STORE side: a wrong offset in the base's field-initializer store
// and in the base's disposer corrupts a neighbouring slot.
// ===========================================================================
BEZEL_TEST(non_generic_subclass_closed_generic_base_layout_9977,
           field_kind_matrix_after_the_t_field) {
    auto r = runAotChecked(
        std::string(kMatrix) +
        "public class Program "
        "  public static method Main() "
        "    using var a := new MInt(\"x\"); "
        "    using var b := new MStr(\"y\"); "
        "    using var c := new MCls(\"z\"); "
        "    using var d := new MDbl(\"w\"); "
        "    Console.WriteLine(a.V); "
        "    Console.WriteLine(b.V); "
        "    Console.WriteLine(c.V); "
        "    Console.WriteLine(d.V); "
        "    Console.WriteLine(a.B().ToString()); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "i42\nsabc\nc7\nd2.5\n42\n");
}
