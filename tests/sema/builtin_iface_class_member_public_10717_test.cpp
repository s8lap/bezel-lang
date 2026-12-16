// Issue #10717 — the §14.2 built-in member predicate matches by NAME and
// ARITY only, so a NON-PUBLIC member discharges the obligation (§11.2,
// §14.2 rule 1, v0.361).
//
// THE RULE
// ========
// spec §11.2 (v0.361) *Interface declaration*:
//
//   "A class implements an interface implicitly: by declaring matching
//    **public** members; …"
//
//   "A member **matches** an interface member when it is declared `public`,
//    has the same name, the same arity (parameter count), …"
//
// and spec §14.2 (v0.361) *Interface conformance* rule 1:
//
//   "1. **T is a class** that lists I (or any interface extending I) in its
//    inheritance clause … Implementation may be direct (the class declares the
//    matching members), inherited (a base class declares them), or
//    compiler-generated (the implicit `Dispose`)."
//
// stdlib §2.18 (v0.361) declares the member the rule means:
//
//   public interface IFormattable
//     method ToString(format: string): string;
//   end IFormattable;
//
// THE DEFECT
// ==========
// The DECLARATION-LESS built-in interfaces carry no synthesized declaration,
// so the §14.2 walk has no interface list to read and both sites defer. The
// compiler's own table then answers the member half with
// `candidateDeclaresMember` (src/sema/TypeResolution_Checks.cpp), which
// matches a candidate's member by NAME and ARITY only:
//
//   if (ms->name == req.member && ms->params.size() == req.arity)
//       return true;
//
// so a `private` / `internal` / `protected` member discharges the obligation.
//
// The USER-declared-interface path already refuses a non-public witness
// (#9398's enum path, #9494's class/record path — `aa597c632`): §11.2's
// publicity clause is enforced there. The DECLARATION-LESS built-in path is
// the one that missed it.
//
// THE FIX
// =======
// The shared member predicate requires the member to be `public`. The
// predicate is the house's existing one — it serves the CLASS side (§14.2
// rule 1) and the VALUE-KIND side (rule 2 / 4 / 7) alike — so the record side
// changes with it, and is measured below.
//
// `Visibility::None` — the parser's default for a member that spells no
// visibility keyword — counts as public: §13.3 requires the keyword (a
// DECLARATION error this compiler does not enforce; #9495 is filed
// separately), and the rest of the compiler reads such a member as accessible
// (`ExprTC::isMemberAccessible`). That is the reading #9398's enum path and
// #9494's class/record path already take.
//
// THE ROWS
// ========
// The reject rows are RED on the base: the base ACCEPTS every one of these
// declarations, and admits the type arguments the author believed the
// obligation excluded.
//
// The suite's one BOUNDARY CONTROL is the MIRROR a naive fix breaks: a class
// that DECLARES the member `public` must still be ADMITTED, and a class that
// INHERITS it from a base class must still be ADMITTED (§14.2 rule 1's
// "inherited (a base class declares them)"). The control runs 200 rounds and
// asserts the printed value, so the leak oracle has something to observe.
//
// The ADMITTING TWINS are GREEN on the base, so they are not gtest rows (lane
// contract §7): they are left for the harvest lane under this lane's probe
// directory (`corpus-candidates/`).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// True iff some ERROR-severity diagnostic contains `needle`.
bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The §14.2 refusal: the driver REJECTED the program at compile time, at a
// real source location (so the row is not green because the compiler CRASHED
// — `failedAtCompileTimeWithRealLocation` answers both), the diagnostic names
// the constraint, the program never runs, and it prints nothing at all.
void expectRefused(const JitResult& r, const std::string& constraint) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "does not satisfy the constraint `" + constraint + "`"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
    assertNoLeak(r);
}

}  // namespace

// The issue's own repro: a CLASS that lists `IFormattable` and declares the
// member PRIVATE. The base admits it at `where T: IFormattable`.
BEZEL_TEST(builtin_iface_class_member_public_10717,
           class_with_private_iformattable_member_is_refused_at_iformattable_bound) {
    auto r = runAot(R"(
module M;
public class C: IFormattable
  private method ToString(format: string): string => "x";
end C;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<C>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    expectRefused(r, "where T: IFormattable");
}

// The same obligation discharged by an `internal` member — §11.2's clause
// names `public`, and the house's other visibilities are not public.
BEZEL_TEST(builtin_iface_class_member_public_10717,
           class_with_internal_iformattable_member_is_refused_at_iformattable_bound) {
    auto r = runAot(R"(
module M;
public class C: IFormattable
  internal method ToString(format: string): string => "x";
end C;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<C>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    expectRefused(r, "where T: IFormattable");
}

// The SAME predicate's RECORD side (§14.2 rule 2: "declares matching
// members"). The issue requires this arm to be MEASURED before the change
// lands, because the predicate is shared.
BEZEL_TEST(builtin_iface_class_member_public_10717,
           record_with_private_iformattable_member_is_refused_at_iformattable_bound) {
    auto r = runAot(R"(
module M;
public record R: IFormattable
  private method ToString(format: string): string => "x";
end R;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<R>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    expectRefused(r, "where T: IFormattable");
}

// The suite's BOUNDARY CONTROL — the MIRROR a naive fix breaks.
//
// §14.2 rule 1: "Implementation may be direct (the class declares the
// matching members), INHERITED (a base class declares them), or
// compiler-generated (the implicit `Dispose`)." A class that DECLARES the
// member `public` conforms, and one that INHERITS it from a base class
// conforms too — so both must stay admitted. A fix that dropped the member
// check, or that required the candidate ITSELF to declare the member, would
// refuse this program.
//
// GREEN on both arms by design; RED under those wrong fixes (named in the
// commit body). The program runs 200 rounds and prints on each turn, so the
// "the program did not run" assertion is an observation and not a tautology,
// and the leak oracle has something to observe.
BEZEL_TEST(builtin_iface_class_member_public_10717,
           class_with_public_iformattable_member_is_admitted) {
    auto r = runAot(R"(
module M;
public class Base
  public method ToString(format: string): string => "x";
end Base;
public class C: Base, IFormattable
end C;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<C>?;
end Use;
public class Program
  public static method Main()
    var i := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "ok\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    assertNoLeak(r);
}
