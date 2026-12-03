// Spec-derived tests for the #10206 fix — §28.3.8's owned-return check
// classifies a STATIC FIELD READ as a borrow for a USER class but not for a
// BUILT-IN heap class (§28.3.4 producers table, §28.9, stdlib §2.16, v0.361).
//
// §28.3.4's producers table: "Static field access `T.f` — or the bare in-scope
// spelling `f` of the declaring type's own static field — with class- or
// interface-typed result | Borrowed (source: the declaring type's static
// storage — K2's always-live source ...)". §28.3.8 then forbids it at an
// `owned` sink: "A borrowed local may not be returned from a method whose
// return type is `owned`." §28.9 fixes the OTHER end of the line: the
// runtime-managed types ("`string`, `Type`, boxed value types, function-typed
// values ... None of them is a class") are never borrows.
//
// The check reaches a LAMBDA through the target function type it is checked
// against (`var f: () -> owned T := lambda() => Holder.M;`). Before the fix
// it fired for a USER class and stayed silent for a BUILT-IN heap class, so
// the program was admitted, the caller disposed a value it does not own, and
// the runtime read freed memory — the issue's ASan SEGV (measured).
//
// `Shared<T>` and `Weak<T>` are ordinary owned class instances (stdlib
// §2.16: "Handles are ordinary owned class instances; `using var`, `owned`
// fields, `move`, owning collections, and every other language-spec §28 rule
// apply unchanged"), and §28.3.8's owning-wrapper bullet names them
// explicitly ("`Shared<T>`, `Weak<T>`, and the other owning collection and
// wrapper types ... follows the *same* owned-vs-borrow rule as any other
// reference return: declared `owned`, the caller takes ownership").
//
// Rows:
//   1. the issue's `Shared<Msg>` repro, rejected with the SAME diagnostic
//      TEXT and at the SAME location as the user-class twin (both asserted);
//   2. the same shape over `Weak<Msg>` (stdlib §2.16) — the sibling owning
//      wrapper §28.3.8's bullet names;
//   3. the same shape over `Mutex` (stdlib §6.2) — a builtin class that is
//      NOT an owning wrapper; §28.3.4's producers table covers it (a
//      class-typed static field read is a borrow) and §28.3.8 rejects the
//      `owned` return;
//   4. the runAot row: the issue's LITERAL repro is rejected at compile time
//      (before the fix it compiled and crashed under ASan).

#include <cstdint>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::hasErrorMessage;
using bezel::test::OwnershipResult;
using bezel::test::parseAndCheckOwnership;
using bezel::test::runAot;

namespace {

// The §28.3.8 diagnostic the owned-return check reports for a borrow.
const char* kOwnedReturnBorrow =
    "a borrow cannot be returned as an `owned` value";

// The issue's repro, parameterised by the static field's TYPE (and its
// initializer): a user class (`Msg`) on one side, a builtin heap class
// (`Shared<Msg>`, `Weak<Msg>`, `Mutex`) on the other. Everything else — the
// lambda, the target function type, the read — is IDENTICAL, so the two
// programs differ only in the TYPE the classifier has to read.
std::string program10206(const std::string& fieldType,
                         const std::string& fieldInit) {
    return
        "module M;\n"
        "public sealed class Msg\n"
        "  public N: int;\n"
        "  public constructor() N := 4; end constructor;\n"
        "end Msg;\n"
        "public class Holder\n"
        "  public static readonly M: " + fieldType + " := " + fieldInit + ";\n"
        "end Holder;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var f: () -> owned " + fieldType +
        " := lambda() => Holder.M;\n"
        "    do\n"
        "      using var s := f();\n"
        "    end;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The 1-based column of `needle`'s first occurrence on `line` of `src` (0 when
// the needle is not on that line). Used to pin that the diagnostic points AT
// the `Holder.M` read and not at some other token of the statement.
std::uint32_t columnOf10206(const std::string& src, std::uint32_t line,
                            const std::string& needle) {
    std::size_t pos = 0;
    for (std::uint32_t l = 1; l <= line; ++l) {
        const std::size_t nl = src.find('\n', pos);
        if (l == line) {
            const std::size_t at = src.find(needle, pos);
            if (at == std::string::npos) return 0;
            if (nl != std::string::npos && at > nl) return 0;
            return static_cast<std::uint32_t>(at - pos + 1);
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return 0;
}

// The ERROR diagnostic carrying `needle`, or a null location when there is
// none. The first match wins — the ownership pass reports this borrow once.
const bezel::Diagnostic* errorWith10206(const OwnershipResult& r,
                                        const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find(needle) != std::string::npos) return &d;
    }
    return nullptr;
}

// The issue's LITERAL repro (a `Shared<Msg>` static field read returned
// through an `owned` return), with the runtime shape the issue measured: the
// caller disposes the value it does not own, and the later read of the
// origin's static then touches freed memory.
const char* kIssueRepro10206 = R"BZL(
module M;
import System;
public sealed class Msg
  public N: int;
  public constructor()
    N := 4;
  end constructor;
end Msg;
public class Holder
  public static readonly M: Shared<Msg> := new Shared<Msg>(new Msg());
end Holder;
public class C
  public static async method Main(): Task<int>
    var f: () -> owned Shared<Msg> := lambda() => Holder.M;
    do
      using var s := f();
      Console.WriteLine(s.Get().N);
    end;
    Console.WriteLine(Holder.M.Get().N);
    return 0;
  end Main;
end C;
)BZL";

} // namespace

// --- REJECT: the built-in heap class twin of the user-class rejection. ---

// #10206: the issue's `Shared<Msg>` repro. The USER-class twin
// (`Holder.M: Msg`) is rejected by §28.3.8's owned-return check; the
// BUILT-IN twin must be rejected the same way — the SAME diagnostic text and
// at the SAME location (the `Holder.M` read), which is what "a borrow may not
// be returned through an `owned` return" means for a built-in heap class.
BEZEL_TEST(builtin_static_field_owned_return_10206,
           shared_static_read_rejected_like_user_class_twin) {
    const std::string userSrc = program10206("Msg", "new Msg()");
    const std::string builtinSrc =
        program10206("Shared<Msg>", "new Shared<Msg>(new Msg())");
    const OwnershipResult ru = parseAndCheckOwnership(userSrc);
    const OwnershipResult rb = parseAndCheckOwnership(builtinSrc);

    BEZEL_EXPECT_TRUE(ru.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(rb.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(ru, kOwnedReturnBorrow));
    BEZEL_EXPECT_TRUE(hasErrorMessage(rb, kOwnedReturnBorrow));

    // The SAME diagnostic TEXT.
    const bezel::Diagnostic* du = errorWith10206(ru, kOwnedReturnBorrow);
    const bezel::Diagnostic* db = errorWith10206(rb, kOwnedReturnBorrow);
    BEZEL_EXPECT_TRUE(du != nullptr);
    BEZEL_EXPECT_TRUE(db != nullptr);
    if (du && db) BEZEL_EXPECT_TRUE(du->message == db->message);

    // The SAME location: both point at the `Holder.M` read of their own
    // source, on the lambda's line.
    if (du) {
        BEZEL_EXPECT_TRUE(du->location.line > 0);
        BEZEL_EXPECT_TRUE(du->location.column ==
                          columnOf10206(userSrc, du->location.line, "Holder.M"));
    }
    if (db) {
        BEZEL_EXPECT_TRUE(db->location.line > 0);
        BEZEL_EXPECT_TRUE(db->location.column ==
                          columnOf10206(builtinSrc, db->location.line,
                                        "Holder.M"));
    }
}

// The sibling owning wrapper §28.3.8's bullet names alongside `Shared<T>`
// (stdlib §2.16) — the same hazard, the same rejection.
BEZEL_TEST(builtin_static_field_owned_return_10206,
           weak_static_read_rejected) {
    const std::string src =
        program10206("Weak<Msg>", "new Weak<Msg>(new Shared<Msg>(new Msg()))");
    const OwnershipResult r = parseAndCheckOwnership(src);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kOwnedReturnBorrow));
    const bezel::Diagnostic* d = errorWith10206(r, kOwnedReturnBorrow);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (d)
        BEZEL_EXPECT_TRUE(d->location.column ==
                          columnOf10206(src, d->location.line, "Holder.M"));
}

// A builtin class that is NOT an owning wrapper: `Mutex` (stdlib §6.2, a
// `public class` with a destructor). §28.3.4's producers table covers it
// ("Static field access `T.f` ... with class- or interface-typed result |
// Borrowed"), and §28.3.8 rejects the `owned` return.
BEZEL_TEST(builtin_static_field_owned_return_10206, mutex_static_read_rejected) {
    const std::string src = program10206("Mutex", "new Mutex()");
    const OwnershipResult r = parseAndCheckOwnership(src);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kOwnedReturnBorrow));
    const bezel::Diagnostic* d = errorWith10206(r, kOwnedReturnBorrow);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (d)
        BEZEL_EXPECT_TRUE(d->location.column ==
                          columnOf10206(src, d->location.line, "Holder.M"));
}

// --- The issue's LITERAL repro, on the AOT path. ---

// Before the fix the program COMPILED and crashed: the caller disposed the
// origin's always-live static handle, so the later `Holder.M.Get().N` read
// freed memory (ASan: "SEGV on unknown address 0x000000000023" in
// `bz$async$M.C$Main$Resume`). The fix rejects it at compile time with the
// §28.3.8 diagnostic, so the program never runs.
BEZEL_TEST(builtin_static_field_owned_return_10206,
           issue_repro_rejected_at_compile_time) {
    const auto r = runAot(kIssueRepro10206);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedReturnBorrow));
    BEZEL_EXPECT_TRUE(!r.ran);
}
