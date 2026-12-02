// fix #10131 / spec §14.2 "Interface conformance" and §5.1 "Reference
// conversions" (v0.361) -- a BUILT-IN type is implicitly convertible to a USER
// interface. A built-in conforms to no user interface (§14.2 rules 1-4 read the
// candidate's own stdlib declaration), so §5.1's closed list has no conversion
// to it. Pre-fix `var u: IUser := a` (a: Array<int>) compiled and the interface
// call SEGFAULTED. Every position routes through ExprTC::checkAssignable.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {
bool hasBuiltinToUserInterfaceDiagnostic(const JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("the built-in ") == std::string::npos) continue;
        if (d.message.find("is not a `IUser`") == std::string::npos) continue;
        if (d.message.find("5.1") == std::string::npos) continue;
        return true;
    }
    return false;
}
}  // namespace

BEZEL_TEST(builtin_to_user_interface_10131, initializer_rejected_spec_14_2_5_1) {
    JitResult r = runAot("module M; import System.Collections.Generic; "
    "public interface IUser method Id(): int; end IUser; "
    ""
    "public class Program "
    "public static method Main(): int  var a: Array<int> := [1, 2, 3]; var u: IUser := a; return u.Id(); end Main; "
    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasBuiltinToUserInterfaceDiagnostic(r));
}

BEZEL_TEST(builtin_to_user_interface_10131, assignment_rejected_spec_14_2_5_1) {
    JitResult r = runAot("module M; import System.Collections.Generic; "
    "public interface IUser method Id(): int; end IUser; "
    ""
    "public class Program "
    "public static method Main(): int  var a: Array<int> := [1, 2, 3]; var u: IUser? := null; u := a; return 0; end Main; "
    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasBuiltinToUserInterfaceDiagnostic(r));
}

BEZEL_TEST(builtin_to_user_interface_10131, argument_rejected_spec_14_2_5_1) {
    JitResult r = runAot("module M; import System.Collections.Generic; "
    "public interface IUser method Id(): int; end IUser; "
    ""
    "public class Program "
    "public static method Take(u: IUser): int return u.Id(); end Take; public static method Main(): int  var a: Array<int> := [1, 2, 3]; return Take(a); end Main; "
    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasBuiltinToUserInterfaceDiagnostic(r));
}

BEZEL_TEST(builtin_to_user_interface_10131, return_rejected_spec_14_2_5_1) {
    JitResult r = runAot("module M; import System.Collections.Generic; "
    "public interface IUser method Id(): int; end IUser; "
    ""
    "public class Program "
    "public static method Make(a: Array<int>): IUser return a; end Make; public static method Main(): int return 0; end Main; "
    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasBuiltinToUserInterfaceDiagnostic(r));
}

BEZEL_TEST(builtin_to_user_interface_10131, literal_element_rejected_spec_14_2_5_1) {
    JitResult r = runAot("module M; import System.Collections.Generic; "
    "public interface IUser method Id(): int; end IUser; "
    ""
    "public class Program "
    "public static method Main(): int  var a: Array<int> := [1, 2, 3]; var us: Array<IUser> := [a]; return 0; end Main; "
    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasBuiltinToUserInterfaceDiagnostic(r));
}

BEZEL_TEST(builtin_to_user_interface_10131, ternary_join_rejected_spec_14_2_5_1) {
    JitResult r = runAot("module M; import System.Collections.Generic; "
    "public interface IUser method Id(): int; end IUser; "
    ""
    "public class Program "
    "public static method Main(): int  var a: Array<int> := [1, 2, 3]; var u: IUser := (if a.Length > 1 then a else a); return 0; end Main; "
    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasBuiltinToUserInterfaceDiagnostic(r));
}

BEZEL_TEST(builtin_to_user_interface_10131, linkedlist_rejected_spec_14_2_5_1) {
    JitResult r = runAot("module M; import System.Collections.Generic; "
    "public interface IUser method Id(): int; end IUser; "
    ""
    "public class Program "
    "public static method Main(): int  using var l := new LinkedList<int>(); var u: IUser := l; return 0; end Main; "
    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasBuiltinToUserInterfaceDiagnostic(r));
}

BEZEL_TEST(builtin_to_user_interface_10131, dictionary_rejected_spec_14_2_5_1) {
    JitResult r = runAot("module M; import System.Collections.Generic; "
    "public interface IUser method Id(): int; end IUser; "
    ""
    "public class Program "
    "public static method Main(): int  var d := new Dictionary<string, int>(); var u: IUser := d; return 0; end Main; "
    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasBuiltinToUserInterfaceDiagnostic(r));
}

BEZEL_TEST(builtin_to_user_interface_10131, set_rejected_spec_14_2_5_1) {
    JitResult r = runAot("module M; import System.Collections.Generic; "
    "public interface IUser method Id(): int; end IUser; "
    ""
    "public class Program "
    "public static method Main(): int  var s := new Set<int>(); var u: IUser := s; return 0; end Main; "
    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasBuiltinToUserInterfaceDiagnostic(r));
}

BEZEL_TEST(builtin_to_user_interface_10131, exception_rejected_spec_14_2_5_1) {
    JitResult r = runAot("module M; import System.Collections.Generic; "
    "public interface IUser method Id(): int; end IUser; "
    ""
    "public class Program "
    "public static method Main(): int  var e := new Exception(\"x\"); var u: IUser := e; return 0; end Main; "
    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasBuiltinToUserInterfaceDiagnostic(r));
}
