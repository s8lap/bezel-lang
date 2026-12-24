// Issue #11012 (the binding-atom part) — `Id<string>((var z := 1; s))` was
// refused at an `owned` parameter as a borrow.
//
// §36.2 clause 3 (v0.376): at a value or runtime-managed substitution the
// `owned` marker "is erased by the substitution", so nobody disposes the
// argument. The atom was classified by its body without asking for the type. A
// body whose type holds no borrow is no borrow now.
//
// On the base the program is refused.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

BEZEL_TEST(bind_atom_value_body_11012,
           body_whose_type_holds_no_borrow_is_no_borrow_spec_36_2) {
    const auto r = bezel::test::runAotChecked(R"(module M;
public record Pt(X: int, Y: int);
public class Program
  static method Id<T>(owned v: T): owned T
    return v;
  end Id;
  public static method Main(): int
    for var i in 0..<60 do
      var s := "a" + i.ToString();
      var p := new Pt(i, 2);
      var a := Program.Id<string>((var z := 1; s));
      var n := Program.Id<int>((var z := 1; i));
      var q := Program.Id<Pt>((var z := 1; p));
      if i = 59 then
        Console.WriteLine(a + s + n.ToString() + q.X.ToString());
      end;
    end;
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "a59a595959\n");
}
