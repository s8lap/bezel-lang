// fix #11613 (§13.7, v0.387): the visibility rules cover the payload fields of
// a choice, the type arguments written in a base list, and the types named in
// a type's own `where` clauses. Both sides are effective visibilities, so a
// `public` type nested in an `internal` class is not visible to everyone.
//
// Every row compiled before the fix. The admitted forms (an `internal` choice,
// a nested type both sides can see, a local type) are the rule cases
// s13_7_7954 and s13_7_7955 and the lane's corpus candidates.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

void refused(const std::string& declarations, const char* needle) {
    auto r = runAot("module M;\nclass Hidden\nend Hidden;\n"
                    "interface IHidden\n  method Go(): int;\nend IHidden;\n"
                    "public interface ITake<T>\n  method Take(n: int): int;\n"
                    "end ITake;\n" +
                    declarations +
                    "class Program\n  public static method Main()\n"
                    "  end Main;\nend Program;\n");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
}

}  // namespace

BEZEL_TEST(declaration_header_visibility_11613, choice_payload_13_7) {
    refused("public choice Ch\n  A(h: Hidden), B;\nend Ch;\n",
            "type `Hidden`, the type of payload field `h` of case `A`, is less "
            "visible than `Ch`");
    refused("public choice Ch\n  A(n: int, f: (Array<Hidden>) -> int), B;\n"
            "end Ch;\n",
            "type `Hidden`, the type of payload field `f` of case `A`");
}

BEZEL_TEST(declaration_header_visibility_11613, base_list_argument_13_7) {
    refused("public class X: ITake<Hidden>\n"
            "  public method Take(n: int): int => n;\nend X;\n",
            "type `Hidden`, a type argument in the base list, is less visible "
            "than `X`");
    refused("public interface J: ITake<Array<Hidden>>\nend J;\n",
            "type `Hidden`, a type argument in the base list, is less visible "
            "than `J`");
}

BEZEL_TEST(declaration_header_visibility_11613, own_constraint_13_7) {
    refused("public class G<T> where T: IHidden\nend G;\n",
            "type `IHidden`, in the constraint on `T`, is less visible than `G`");
    refused("public choice C<T> where T: IHidden\n  A(x: T), B;\nend C;\n",
            "type `IHidden`, in the constraint on `T`, is less visible than `C`");
}

BEZEL_TEST(declaration_header_visibility_11613, effective_visibility_13_7) {
    refused("class Outer\n  public interface IIn\n    method G(): int;\n"
            "  end IIn;\nend Outer;\n"
            "public class X: Outer.IIn\n  public method G(): int => 1;\n"
            "end X;\n",
            "base type `IIn` is less visible than `X`");
}
