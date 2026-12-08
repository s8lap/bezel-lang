// #10434 (§12.5, v0.361): the §12.5 abstract-member COMPLETENESS obligation
// was judged for MODULE-LEVEL types only, so a NESTED class (§11.6) that
// leaves an inherited abstract member unimplemented was accepted — and, when
// the inherited member was a USER abstract method, the call through it
// SEGFAULTED at run time (a NULL vtable slot).
//
// THE DEFECT. `Resolver::checkAbstractImplementations`
// (src/sema/TypeResolution_Checks.cpp) walked `ctx_.module()->children` —
// the module's own types (and the §21.10 method-local types, which are
// registered there too) — and nothing else. A nested type is a MEMBER of its
// enclosing type, not a child of the module, so it was never visited: no
// obligation was ever collected for it, and the §12.5 rule ("every concrete
// subclass must override it") was never applied to it. The MODULE-LEVEL twin
// of every shape below is rejected — so the gap was exactly the nesting.
//
// The rows below are the REJECTION side of the rule (each is RED without the
// fix: on the base the program compiles clean). The ADMITTING side — the
// complete nested class, and the `abstract` nested class, which §12.5
// excuses — is left to the conformance corpus (the lane's probe directory,
// `corpus-candidates/`), because those programs are green on the base too.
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

// THE ISSUE'S REPRO (issue #10434), verbatim: a class nested in a class that
// inherits a USER abstract method and leaves it unimplemented. On the base
// this compiles CLEAN, and the call through the inherited member dispatches
// through a NULL vtable slot (a SIGSEGV at run time). §12.5 refuses the
// declaration: a concrete class must implement every inherited abstract
// member.
BEZEL_TEST(nested_abstract_completeness_10434,
           nested_class_missing_abstract_member_rejected_spec_12_5) {
    auto r = runAot(std::string(R"(
module P;
public abstract class Base
  public abstract method Draw(): int;
end Base;
public class Outer
  public class Inner : Base
    public constructor() end constructor;
  end Inner;
end Outer;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `Inner` does not implement inherited abstract "
           "member `Draw`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE SAME RULE, TWO LEVELS DEEP. §11.6 admits a nested type at any depth, so
// the obligation reaches `Inner` inside `Middle` inside `Outer` exactly as it
// reaches a type nested one level down.
BEZEL_TEST(nested_abstract_completeness_10434,
           nested_class_two_levels_deep_rejected_spec_12_5) {
    auto r = runAot(std::string(R"(
module P;
public abstract class Base
  public abstract method Draw(): int;
end Base;
public class Outer
  public class Middle
    public class Inner : Base
      public constructor() end constructor;
    end Inner;
  end Middle;
end Outer;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `Inner` does not implement inherited abstract "
           "member `Draw`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE SAME RULE, NESTED IN A RECORD. §11.6 admits a nested type in a record
// as well as in a class, and the obligation is the type's own — a record
// cannot be inherited from (§9.6), so the nested type's own base clause is
// what carries it.
BEZEL_TEST(nested_abstract_completeness_10434,
           nested_class_in_record_missing_abstract_member_rejected_spec_12_5) {
    auto r = runAot(std::string(R"(
module P;
public abstract class Base
  public abstract method Draw(): int;
end Base;
public record Outer
  public class Inner : Base
    public constructor() end constructor;
  end Inner;
end Outer;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `Inner` does not implement inherited abstract "
           "member `Draw`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE SAME RULE, NESTED IN A METHOD-LOCAL RECORD. §21.10 says "A local
// record's own body may itself contain §11.6 nested member types, which
// follow their own rules", so a nested type in a local record carries the
// same §12.5 obligation — and it is REACHED by this walk: a §21.10 local
// type is registered in `ctx_.module()->children`, and `visitTypeAndNested`
// walks its own members. (The nested type's inheritance clause is recorded
// only since #9825's fix, 40c638b88: a local type's body is walked by
// `resolveTypesInStmt`, not by `resolveTypeDecl`, so the nested type's
// `TypeSymbol` was not found and its base list stayed EMPTY.)
BEZEL_TEST(nested_abstract_completeness_10434,
           nested_class_in_local_record_missing_abstract_member_rejected_spec_12_5) {
    auto r = runAot(std::string(R"(
module P;
public abstract class Base
  public abstract method Draw(): int;
end Base;
public class Program
  public static method Main(): int
    record LR(K: int)
      private class Sq : Base
        public constructor() end constructor;
      end Sq;
    end LR;
    return 0;
  end Main;
end Program;
)"));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `Sq` does not implement inherited abstract "
           "member `Draw`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE SAME RULE, ON A BUILT-IN BASE. stdlib §1's *Extensibility* row opens
// `TextReader` (§7.4) to user subclasses, and §7.4 declares `Read()` and
// `ReadLine()` abstract — so a user subclass that leaves `Read()` unimplemented
// is abstract in everything but name, whether it is declared at module level
// or nested. (The module-level shape is #9336's; this row is the nested twin.)
BEZEL_TEST(nested_abstract_completeness_10434,
           nested_class_builtin_base_missing_read_rejected_spec_12_5) {
    auto r = runAot(std::string(R"(
module P;
public class Outer
  public class Inner : TextReader
    public constructor() end constructor;
    public override method ReadLine(): string?
      return null;
    end ReadLine;
  end Inner;
end Outer;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `Inner` does not implement inherited abstract "
           "member `Read`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
