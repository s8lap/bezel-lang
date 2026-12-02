// Regression tests for issue #10146 — a value of a BUILT-IN INTERFACE type
// (`IList<int>`, `IEnumerable<int>`, `IDisposable`) was implicitly converted
// to an UNRELATED user interface with no diagnostic.
//
// §5.1 *Reference conversions* (v0.361) is a closed list ("The following
// conversions are implicit"), and the only row that starts from an interface
// is "interface to extended interface, directly or transitively". A built-in
// interface's extension list is its standard-library declaration, which names
// no user interface (§14.2 *Interface conformance* reads a type's own
// declaration), so no built-in interface value converts to a user interface.
// #10131 refused the built-in CLASS sources; the arm it extended is keyed on a
// built-in class head, so an interface source still reached the catch-all
// accept — and a user-interface call on the value dispatched on an object that
// implements none of the interface's members.
//
// The mirror direction (a user interface that EXTENDS `IList<int>` converted
// to `IList<int>`) is "interface to extended interface" and stays admitted;
// that control lives in the conformance corpus, not here.
//
// Cite: spec §5.1 *Reference conversions*, §14.2, v0.361.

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
void expectRejected(const std::string& program, const char* fromHead,
                    const char* toIface, std::uint32_t line,
                    std::uint32_t column) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    static const std::regex kLoc(R"(^[^:]*:(\d+):(\d+): (.*)$)");
    const std::string needle = std::string("the built-in interface `") +
                               fromHead + "` does not extend the interface `" +
                               toIface + "`";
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

// The shared prelude: an unrelated user interface, a generic one, and one that
// EXTENDS `IList<int>` (the conversion's reverse direction is a downcast).
const char* kPrelude = R"BZ(module M;
import System.Collections.Generic;
public interface IUser
  method Id(): int;
end IUser;
public interface IBox<T>
  method Get(): T;
end IBox;
public interface IMine: IList<int>
  method Extra(): int;
end IMine;
)BZ";

}  // namespace

// (1) The issue's literal repro: `IList<int>` at an unrelated user interface.
BEZEL_TEST(builtin_interface_to_user_interface_10146, ilist_local_to_user_interface_rejected_spec_5_1) {
    expectRejected(R"BZ(module M;
import System.Collections.Generic;
public interface IUser
  method Id(): int;
end IUser;
class C
  public static method Main(): int
    var a: Array<int> := [1];
    var l: IList<int> := a;
    var u: IUser := l;
    return 0;
  end Main;
end C;
)BZ",
                   "IList", "IUser", 10, 21);
}

// (2) `IEnumerable<int>` source (the issue's second spelling).
BEZEL_TEST(builtin_interface_to_user_interface_10146, ienumerable_local_to_user_interface_rejected_spec_5_1) {
    expectRejected(std::string(kPrelude) + R"BZ(class C
  public static method Main(): int
    var a: Array<int> := [1];
    var s: IEnumerable<int> := a;
    var u: IUser := s;
    return 0;
  end Main;
end C;
)BZ",
                   "IEnumerable", "IUser", 16, 21);
}

// (3) `IDisposable` source (the issue's third spelling).
BEZEL_TEST(builtin_interface_to_user_interface_10146, idisposable_local_to_user_interface_rejected_spec_5_1) {
    expectRejected(std::string(kPrelude) + R"BZ(class C
  public static method Main(): int
    using var o: IDisposable := new Exception("x");
    var u: IUser := o;
    return 0;
  end Main;
end C;
)BZ",
                   "IDisposable", "IUser", 15, 21);
}

// (4) An argument position, and a GENERIC user interface target.
BEZEL_TEST(builtin_interface_to_user_interface_10146, ilist_argument_to_generic_user_interface_rejected_spec_5_1) {
    expectRejected(std::string(kPrelude) + R"BZ(class C
  public static method Take(b: IBox<int>): int => 0;
  public static method Main(): int
    var a: Array<int> := [1];
    var l: IList<int> := a;
    return Take(l);
  end Main;
end C;
)BZ",
                   "IList", "IBox", 17, 17);
}

// (5) The reverse of the admitted mirror: `IList<int>` at a user interface
// that EXTENDS it — a base-to-derived conversion, never implicit.
BEZEL_TEST(builtin_interface_to_user_interface_10146, ilist_to_user_interface_extending_it_rejected_spec_5_1) {
    expectRejected(std::string(kPrelude) + R"BZ(class C
  public static method Main(): int
    var a: Array<int> := [1];
    var l: IList<int> := a;
    var u: IMine := l;
    return 0;
  end Main;
end C;
)BZ",
                   "IList", "IMine", 16, 21);
}

// (6) A generic method's `IEnumerable<T>` parameter: the type argument is a
// type parameter, the head is still the built-in.
BEZEL_TEST(builtin_interface_to_user_interface_10146, generic_ienumerable_param_to_user_interface_rejected_spec_5_1) {
    expectRejected(std::string(kPrelude) + R"BZ(class C
  public static method G<T>(s: IEnumerable<T>): int
    var u: IUser? := s;
    return 0;
  end G;
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "IEnumerable", "IUser", 14, 22);
}
