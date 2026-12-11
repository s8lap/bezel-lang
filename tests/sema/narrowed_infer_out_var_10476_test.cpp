// Spec-derived regression tests for issue #10476, the inline `out var`
// spelling: the type an inline `out var` recipient is declared at was
// inferred from the call's by-value arguments at their DECLARED types, so a
// §7.4-narrowed `int?` argument bound `T := int?` there, while the call's
// own inference (#10499) bound `T := int`.
//
// Spec (docs/Bezel_Language_Spec.md, v0.361):
//   §14.5 phase 1: "a parameter type that is a bare type parameter X binds X
//     to the argument's static type".
//   §22.6 *The argument's static type*: "a read of a binding §7.4 has
//     narrowed non-null is of its non-nullable type".
//   §22.4: "`out var name` declares a new variable inline. Its type is
//     inferred from the method's `out` parameter declaration".
// So `Fill<T>(x: T, out y: T)` at a narrowed `n: int?` binds `T := int` and
// `out var z` is an `int`.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

void expectRuns(const std::string& p, const char* out) {
    auto r = runAotChecked(p);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(out));
}

}  // namespace

// -- A value carrier: `out var z` is `int`, so `var q: int := z` compiles.
//    Was "the initializer for `q` is nullable but the target type is
//    non-nullable (§7)".
BEZEL_TEST(sema_narrowed_infer_out_var_10476,
           narrowed_int_local_out_var_is_non_nullable_spec_22_4) {
    expectRuns(
        "module P;\n"
        "public class Cv\n"
        "  public static method Fill<T>(x: T, out y: T) y := x; end Fill;\n"
        "end Cv;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var n: int? := 41;\n"
        "    if n <> null then\n"
        "      Cv.Fill(n, out var z);\n"
        "      var q: int := z;\n"
        "      Console.WriteLine(q);\n"
        "    end if;\n"
        "  end Main;\n"
        "end Program;\n",
        "41\n");
}

// -- A reference carrier, narrowed PARAMETER: `out var z` is `string`, so a
//    member access needs no narrowing. Was "member access `.Length` on a
//    nullable value requires narrowing it to non-null first (§7.4)".
BEZEL_TEST(sema_narrowed_infer_out_var_10476,
           narrowed_string_parameter_out_var_is_non_nullable_spec_22_4) {
    expectRuns(
        "module P;\n"
        "public class Cv\n"
        "  public static method Fill<T>(x: T, out y: T) y := x; end Fill;\n"
        "end Cv;\n"
        "public class Program\n"
        "  public static method Run(s: string?)\n"
        "    if s <> null then\n"
        "      Cv.Fill(s, out var z);\n"
        "      Console.WriteLine(z.Length);\n"
        "    end if;\n"
        "  end Run;\n"
        "  public static method Main() Run(\"abc\"); Run(\"hello\"); end Main;\n"
        "end Program;\n",
        "3\n5\n");
}
