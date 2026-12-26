// fix #11550 — a MEMBER call on a type parameter bounded by an interface
// whose type argument is NOT the parameter lowered to MALFORMED IR and the
// compiler aborted (spec §14.2 *Constraints*, §11.2 *Interface declaration*,
// §9.1–§9.5 *numeric types*, §2.8.3 rule 4 — v0.377).
//
// MEASURED on the staging tip f8446fa63 (shared build
// /mnt/fast/shared-builds/f8446fa630fb247561a49fb6e7ec6ea058f38528):
//
//     module M;
//     import System;
//     public class Program
//       static method F<T>(v: T): int where T: IComparable<string>
//         return v.CompareTo("abc");
//       end F;
//       public static method Main(): int
//         var v: string := "abc";
//         Console.WriteLine(Program.F(v));
//         return 0;
//       end Main;
//     end Program;
//
//   bezelc: rc=1, and before the diagnostic:
//
//     SExt only operates on integer
//       %cmp.rsx = sext ptr @.bz.str.72 to i32
//     bezelc: codegen error: IR verification failed (malformed IR emitted;
//     see report above)
//
// §14.2 admits the constraint `where T: IComparable<string>` (its own worked
// example is `where T: IComparable<int>`), and §11.2 makes the constrained
// member call an ordinary interface call on the type parameter's value.
//
// The numeric `CompareTo` arm looked at the receiver only. In the placeholder
// body of a generic method the receiver `T` reads as `int`, so the string was
// widened as an integer. Now the ARGUMENT must be a number, and it converts to
// the receiver's type (§5.1), which also cures `double.CompareTo(int)`.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

// ── T1 — THE MINIMAL REPRO (the issue's own program): the constrained member
// call on the type parameter, at the concrete type `string`. §14.2's own
// worked example (the `where T: IComparable<int>` one) is the same shape.
BEZEL_TEST(codegen_icomparable_string_bound_11550,
           IComparable_string_bound_compareto_spec_14_2_11_2) {
    auto r = runAot(
        "module M11550A; "
        "import System; "
        "public class Program "
        "  static method F<T>(v: T): int where T: IComparable<string> "
        "    return v.CompareTo(\"abc\"); "
        "  end F; "
        "  public static method Main(): int "
        "    var v: string := \"abc\"; "
        "    Console.WriteLine(Program.F(v)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
}

// ── T2 — THE ORACLE THAT DISTINGUISHES "COMPILED" FROM "ANSWERED". The
// same constrained call, comparing against a DIFFERENT string: §9.6's
// ordering says "abc" < "abd", so the answer is negative. A fix that
// compiled by skipping the comparison would answer 0 here too, so this row
// is what makes the first one an oracle.
BEZEL_TEST(codegen_icomparable_string_bound_11550,
           IComparable_string_bound_compareto_orders_spec_9_6_14_2) {
    auto r = runAot(
        "module M11550B; "
        "import System; "
        "public class Program "
        "  static method F<T>(v: T, other: string): int where T: IComparable<string> "
        "    return v.CompareTo(other); "
        "  end F; "
        "  public static method Main(): int "
        "    var v: string := \"abc\"; "
        "    Console.WriteLine(Program.F(v, \"abd\")); "
        "    Console.WriteLine(Program.F(v, \"abc\")); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("-1\n0\n"));
}

// ── T3 — THE SAME CALL IN A LAMBDA: the receiver there is the LAMBDA's own
// parameter, typed by the enclosing method's type parameter, so the erased
// template reaches the fast path through a second door.
BEZEL_TEST(codegen_icomparable_string_bound_11550,
           IComparable_string_bound_compareto_in_lambda_spec_27_3_14_2) {
    auto r = runAot(
        "module M11550C; "
        "import System; "
        "public class Program "
        "  static method F<T>(v: T): int where T: IComparable<string> "
        "    var g := lambda(x: T): int => x.CompareTo(\"abc\"); "
        "    return g(v); "
        "  end F; "
        "  public static method Main(): int "
        "    var v: string := \"abc\"; "
        "    Console.WriteLine(Program.F(v)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
}

// ── T4 — THE SAME CALL ON A FIELD OF THE TYPE PARAMETER: the receiver is
// read out of a generic holder, so the erased template's receiver is the
// holder's field slot, not a parameter.
BEZEL_TEST(codegen_icomparable_string_bound_11550,
           IComparable_string_bound_compareto_on_field_spec_14_2) {
    auto r = runAot(
        "module M11550D; "
        "import System; "
        "public class Holder<T> "
        "  public V: T; "
        "  public constructor(v: T) "
        "    V := v; "
        "  end constructor; "
        "end Holder; "
        "public class Program "
        "  static method F<T>(h: Holder<T>): int where T: IComparable<string> "
        "    return h.V.CompareTo(\"abc\"); "
        "  end F; "
        "  public static method Main(): int "
        "    var h: Holder<string> := new Holder<string>(\"abc\"); "
        "    Console.WriteLine(Program.F(h)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
}

// ── T5 — THE OTHER MALFORMED FAMILY: the bound's type argument is the
// `decimal` type, whose lowering is a 16-byte STRUCT (§4.4), not a pointer.
// The pointer family (T1) and the struct family are separate shapes of the
// same widening defect, and the struct one reached the same
// `SExt only operates on integer`.
BEZEL_TEST(codegen_icomparable_string_bound_11550,
           IComparable_decimal_bound_compareto_spec_4_4_14_2) {
    auto r = runAot(
        "module M11550E; "
        "import System; "
        "public class Program "
        "  static method F<T>(v: T): int where T: IComparable<decimal> "
        "    return v.CompareTo(3m); "
        "  end F; "
        "  public static method Main(): int "
        "    var v: decimal := 5m; "
        "    Console.WriteLine(Program.F(v)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1\n"));
}

// ── T6 — THE MEMORY NET under the ASan/LSan oracle (`runAotChecked`): the
// same constrained call over a loop of 200 strings, so a run that merely
// avoided the abort but leaked the argument would be caught.
BEZEL_TEST(codegen_icomparable_string_bound_11550,
           IComparable_string_bound_loop_is_leak_free_spec_14_2_37_8) {
    auto r = runAotChecked(
        "module M11550F; "
        "import System; "
        "public class Program "
        "  static method F<T>(v: T): int where T: IComparable<string> "
        "    return v.CompareTo(\"abc\"); "
        "  end F; "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    var i := 0; "
        "    while i < 200 do "
        "      var s: string := \"abc\"; "
        "      acc := acc + Program.F(s); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("acc=0\n"));
}

// ── T7: the argument converts to the receiver's type (§5.1). An integer at a
// `double` or `float` receiver aborted the compiler the same way:
// `FPExt only operates on FP`. The unsigned arguments pin the sign.
BEZEL_TEST(codegen_icomparable_string_bound_11550,
           numeric_compareto_converts_its_argument_spec_5_1_stdlib_9_2) {
    auto r = runAot(
        "module M11550H; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var d: double := 5.5; "
        "    var f: float := 5.5f; "
        "    var n: long := 9L; "
        "    var u: uint := 4000000000u; "
        "    var m: long := -1L; "
        "    Console.WriteLine($\"{d.CompareTo(n)} {d.CompareTo(3)} {f.CompareTo(3)}\"); "
        "    Console.WriteLine($\"{d.CompareTo(u)} {m.CompareTo(u)}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("-1 1 1\n-1 -1\n"));
}

// fix #11570 (§7.4): a narrowed `T?` receiver is read as a `T`. It kept its
// null flag and the compiler stopped with malformed IR.
BEZEL_TEST(codegen_icomparable_string_bound_11550,
           numeric_compareto_on_a_narrowed_receiver_11570_spec_7_4) {
    auto r = runAot(
        "module M11570; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var n: int? := 4; "
        "    var m: long? := 5L; "
        "    var d: double? := 7.5; "
        "    if n is not null and m is not null and d is not null then "
        "      Console.WriteLine($\"{n.CompareTo(5)} {m.CompareTo(n)} {d.CompareTo(n)}\"); "
        "    end if; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("-1 1 1\n"));
}
