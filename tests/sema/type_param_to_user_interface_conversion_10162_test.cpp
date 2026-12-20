// Regression tests for issue #10162 — a value of a TYPE PARAMETER whose
// constraints do NOT guarantee conformance to a USER interface was implicitly
// converted to that interface with NO diagnostic.
//
// §5.1 *Reference conversions* (v0.363) is a closed list ("The following
// conversions are implicit"), and its type-parameter row reads: "a type
// parameter to an interface or class its constraints guarantee conformance to
// (§14.2 — a type-bound constraint `where T: IFoo` / `where T: SomeClass`,
// directly or through a `where T: U` chain)". §14.2 *Interface conformance*
// rule 6 spells the guarantee out: "T is a type parameter whose constraints
// guarantee conformance to I: a type-bound constraint naming I or an interface
// extending I, or a class bound naming a class that conforms to I under rule 1,
// directly or through a `where T: U` chain."
//
// So a type parameter's SURFACE is its CONSTRAINT SET, not its spelling:
// `where T: IList<int>` guarantees conformance to `IList<int>` and to nothing
// else — a built-in interface's extension list is its standard-library
// declaration, which names no user interface — so a `T` bounded only by a
// built-in interface does NOT convert to an unrelated user interface.
//
// `checkAssignable` had NO arm for that row: every type parameter was accepted
// at every target and fell through to the catch-all. #10146 refused the
// CONCRETE twin (a built-in interface VALUE at a user interface) and
// deliberately skips a type-parameter source, so this shape survived it.
//
// The admitting shapes — the issue's own controls, and the `override` /
// interface-implementation bodies that INHERIT their constraint set (§14.2
// *Constraints on overrides and interface implementations*) — are GREEN on the
// pre-fix base, so they are CONFORMANCE CORPUS candidates, not rows here.
//
// Cite: spec §5.1 *Reference conversions*, §14.2 *Interface conformance*
// rule 6, v0.363.

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <cstdint>
#include <regex>
#include <sstream>
#include <string>

using bezel::test::runAot;

namespace {

// The program is rejected with the arm's wording at exactly `line:column` —
// ONE diagnostic. The AOT harness packs the driver's whole stderr into one
// `Diagnostic`, so each real diagnostic's `<path>:<line>:<col>: ` prefix is
// parsed out of the message text, one line at a time.
void expectRejected(const std::string& program, const char* typeParam,
                    const char* toIface, std::uint32_t line,
                    std::uint32_t column) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    static const std::regex kLoc(R"(^[^:]*:(\d+):(\d+): (.*)$)");
    const std::string needle = std::string("the type parameter `") + typeParam +
                               "` does not conform to the interface `" + toIface +
                               "`";
    std::size_t n = 0;
    std::uint32_t gotLine = 0, gotColumn = 0;
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::istringstream in(d.message);
        std::string text;
        while (std::getline(in, text)) {
            std::smatch m;
            if (!std::regex_match(text, m, kLoc)) continue;
            if (m[3].str().find(needle) == std::string::npos) continue;
            if (n++ == 0) {
                gotLine = static_cast<std::uint32_t>(std::stoul(m[1].str()));
                gotColumn = static_cast<std::uint32_t>(std::stoul(m[2].str()));
            }
        }
    }
    BEZEL_EXPECT_EQ(n, std::size_t(1));
    BEZEL_EXPECT_EQ(gotLine, line);
    BEZEL_EXPECT_EQ(gotColumn, column);
}

}  // namespace

// (1) The issue's literal repro: a type parameter bounded only by a BUILT-IN
// interface, converted to an unrelated USER interface.
BEZEL_TEST(type_param_to_user_interface_conversion_10162,
           builtin_bound_to_user_interface_rejected_spec_5_1) {
    expectRejected(R"BZ(module M;
import System.Collections.Generic;
public interface IUser
  method Id(): int;
end IUser;
public interface IMine: IList<int>
  method Extra(): int;
end IMine;
public interface IMyEn<T>: IEnumerable<T>
  method Extra(): int;
end IMyEn;
public interface IUser2: IUser
  method Two(): int;
end IUser2;
class U
  public static method F<T>(m: T): int where T: IList<int>
    var x: IUser := m;
    return 0;
  end F;
end U;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "T", "IUser", 17, 21);
}

// (2) The same shape at an ARGUMENT position: the conversion site there is
// the parameter's declared type.
BEZEL_TEST(type_param_to_user_interface_conversion_10162,
           builtin_bound_argument_to_user_interface_rejected_spec_5_1) {
    expectRejected(R"BZ(module M;
import System.Collections.Generic;
public interface IUser
  method Id(): int;
end IUser;
public interface IMine: IList<int>
  method Extra(): int;
end IMine;
class U
  public static method G(x: IUser): int => 1;
  public static method F<T>(m: T): int where T: IList<int>
    return G(m);
  end F;
end U;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "T", "IUser", 12, 14);
}

// (3) The same shape at a NULLABLE user-interface target: §5.1's nullable
// lift composes with the reference conversion, it does not reopen the hole.
BEZEL_TEST(type_param_to_user_interface_conversion_10162,
           builtin_bound_to_nullable_user_interface_rejected_spec_5_1) {
    expectRejected(R"BZ(module M;
import System.Collections.Generic;
public interface IUser
  method Id(): int;
end IUser;
public interface IMine: IList<int>
  method Extra(): int;
end IMine;
class U
  public static method F<T>(m: T): int where T: IList<int>
    var x: IUser? := m;
    return 0;
  end F;
end U;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "T", "IUser", 11, 22);
}

// (4) The DOWNCAST direction: a user interface that EXTENDS the built-in one
// (`IMine: IList<int>`) — §5.1 converts an interface to an interface it
// extends, never the reverse.
BEZEL_TEST(type_param_to_user_interface_conversion_10162,
           builtin_bound_to_user_interface_extending_it_rejected_spec_5_1) {
    expectRejected(R"BZ(module M;
import System.Collections.Generic;
public interface IUser
  method Id(): int;
end IUser;
public interface IMine: IList<int>
  method Extra(): int;
end IMine;
class U
  public static method F<T>(m: T): int where T: IList<int>
    var x: IMine := m;
    return 0;
  end F;
end U;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "T", "IMine", 11, 21);
}

// (5) The UNCONSTRAINED type parameter: §14.2 *Type-parameter bounds* — "an
// unconstrained `U` contributes only `Object`'s surface" — so no user
// interface is guaranteed.
BEZEL_TEST(type_param_to_user_interface_conversion_10162,
           unconstrained_type_param_to_user_interface_rejected_spec_5_1) {
    expectRejected(R"BZ(module M;
public interface IUser
  method Id(): int;
end IUser;
class U
  public static method F<T>(m: T): int
    var x: IUser := m;
    return 0;
  end F;
end U;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "T", "IUser", 7, 21);
}
