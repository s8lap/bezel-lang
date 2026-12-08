// #10440 (§11.2 / §14.2 rule 1, v0.361): the §11.2 interface-CONFORMANCE
// obligation was judged for MODULE-LEVEL types only, so a class NESTED in
// another type (§11.6) that lists an interface was never checked against
// §11.2's obligation to declare matching public members.
//
// THE DEFECT. The conformance machinery lives in
// `Resolver::checkAbstractImplementations` (src/sema/TypeResolution_Checks.cpp)
// — the same loop #10434's §12.5 completeness arm lives in — and its outer
// walk read `ctx_.module()->children` and nothing else. A nested type is a
// MEMBER of its enclosing type, not a child of the module, so its own
// inheritance clause was never judged: a nested class whose interface member
// had the WRONG SIGNATURE, or did not exist as a property, or was not
// `public`, compiled clean.
//
// A nested class that lists an interface and declares NO member for it was
// already refused from #10434's commit onward — an interface member IS an
// abstract member, so the §12.5 arm reports it, with the same wording the
// module-level twin gets. What the §12.5 arm does NOT decide is the rest of
// §11.2: the member's SIGNATURE, the property and indexer obligations, and
// the `public` clause. These rows are that rest.
//
// The rows below are the REJECTION side of the rule (each is RED without the
// fix: on the base the program compiles clean). The ADMITTING side — a nested
// class that conforms — is left to the conformance corpus (the lane's probe
// directory, `corpus-candidates/`), because that program is green on the
// base too.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// A `Main` that does nothing, so a row's verdict is the DECLARATION's and not
// something the body happens to trip over.
const char* kMain = R"(
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)";

}  // namespace

// §11.2's MATCHING RULE, on a nested type: the implementing member's return
// type must be EXACTLY the interface member's ("return types must match
// exactly (no covariance)"). `Sq` below is nested in `Outer` (§11.6) and
// lists `IShape`, but its `Area` returns a `string` where the interface
// declares an `int` — the itable slot would be filled by a function of the
// wrong shape.
BEZEL_TEST(nested_interface_conformance_10440,
           nested_class_interface_member_signature_mismatch_rejected_spec_11_2) {
    auto r = runAot(std::string(R"(
module P;
import System;
public interface IShape
  method Area(): int;
end IShape;
public class Outer
  private class Sq: IShape
    public constructor() end constructor;
    public method Area(): string => "x";
  end Sq;
end Outer;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "method `Area` does not match interface `IShape`'s return type"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// §11.2 / §23: an interface PROPERTY needs a matching public PROPERTY on the
// implementing type — a field is not a property and cannot be installed in
// the itable (the call through it would invoke a null function pointer).
BEZEL_TEST(nested_interface_conformance_10440,
           nested_class_interface_property_missing_rejected_spec_11_2) {
    auto r = runAot(std::string(R"(
module P;
import System;
public interface IShape
  method Area(): int;
  property Size: int;
end IShape;
public class Outer
  private class Sq: IShape
    public constructor() end constructor;
    public method Area(): int => 1;
  end Sq;
end Outer;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "class `Sq` does not implement interface property `Size`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// §11.2 / §14.2 rule 1: "A member matches an interface member when it is
// declared `public`". The nested class declares its `Area` `private`, so it
// does not match, and the obligation is undischarged.
BEZEL_TEST(nested_interface_conformance_10440,
           nested_class_interface_member_not_public_rejected_spec_11_2) {
    auto r = runAot(std::string(R"(
module P;
import System;
public interface IShape
  method Area(): int;
end IShape;
public class Outer
  private class Sq: IShape
    public constructor() end constructor;
    private method Area(): int => 1;
  end Sq;
end Outer;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "class `Sq` does not implement interface `IShape`'s member `Area` "
           "— the matching member must be declared `public`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
