// Regression tests for issue #11548 — §2.7 rule 1 / §36.6 (v0.377): a type
// parameter named `Task` in a RETURN position is read as the built-in task —
// the method is refused.
//
// §2.7 (v0.377) rule 1, quoted: "The type parameters in scope are among the
// types this rule finds, each of arity 0, and like every type found here they
// are matched by name and arity (§2.2): inside `class Box<Array>`, a bare
// `Array` is the type parameter, `Array<int>` passes over it to the
// always-available `Array<T>`".
//
// So a type parameter named `Task` (or `OwningTask`, or any other built-in
// name) SHADOWS the always-available built-in of that name: the return type
// `Task` in `class G<Task>` is the class's own type parameter, not the task,
// and §36.6's mint-announcing return rule ("An unmarked mint-announcing
// return type is itself ownership-transferring for the container, as an
// `owned` return is") does not apply to it.
//
// The ownership layer read the return type's SPELLING (`returnType_->name`)
// and compared the head against `"Task"`, so a type parameter that happened
// to be spelled `Task` was taken for the built-in. The answer is the
// resolver's: `TypeRef::isResolvedTypeParam` records what the spelling
// resolved to.
//
// Every row below is RED on the pre-fix base.
//
// per §2.7 rule 1, §36.6, v0.377, #11548.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The program's stdout with a SINGLE trailing line-ending stripped —
// Console.WriteLine appends Console.NewLine ("\n" on Unix, "\r\n" on
// Windows), so the bare value is the platform-independent expectation.
std::string stdoutOf(const bezel::test::JitResult& r) {
    std::string out = r.stdoutText;
    if (!out.empty() && out.back() == '\n') {
        out.pop_back();
        if (!out.empty() && out.back() == '\r') out.pop_back();
    }
    return out;
}

// The program compiled, ran to completion under the ASan/LSan net, and
// printed exactly `out`. The toolchain-skip check is LOUD (never an absorbing
// guard): a box whose clang cannot link ASan FAILS the row instead of
// reporting a clean pass that proved nothing.
void expectPrinted(const std::string& src, const std::string& out) {
    auto r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(stdoutOf(r), out);
}

// ---------------------------------------------------------------------------
// ROW 1 — a type parameter named `Task` in a RETURN position.
//
// `class G<Task>` declares `Task` as the class's own type parameter, so in
// `Go(x: Task): Task` the return type is that parameter — not the built-in
// task. The method returns its argument, and the program compiles and runs.
//
// ON THE BASE the program was REFUSED with §36.6's Task-family message: "a
// borrow may not be returned through the non-`async` `Task`-family return
// `Task<…>`: an unmarked `Task` return is container-ownership-transferring —
// the caller owns and disposes the task frame".
// ---------------------------------------------------------------------------
BEZEL_TEST(task_typeparam_return_11548, task_typeparam_return_admitted_2_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public class G<Task> "
        "  public method Go(x: Task): Task "
        "    return x; "
        "  end Go; "
        "end G; "
        "public class Program "
        "  public static method Main(): int "
        "    using var g := new G<string>(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectPrinted(src, "ok");
}

// ---------------------------------------------------------------------------
// ROW 2 — a METHOD's own type parameter named `Task`.
//
// §2.7 rule 1: "A type parameter is found at the link of the declaration that
// declares it: a method's or a generic extension block's … in local scope".
// So `method Go<Task>(x: Task): Task` binds `Task` to the method's own
// parameter.
//
// ON THE BASE the program was REFUSED with §36.6's Task-family message.
// ---------------------------------------------------------------------------
BEZEL_TEST(task_typeparam_return_11548,
           method_own_task_typeparam_return_admitted_2_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public class G "
        "  public method Go<Task>(x: Task): Task "
        "    return x; "
        "  end Go; "
        "end G; "
        "public class Program "
        "  public static method Main(): int "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectPrinted(src, "ok");
}

// ---------------------------------------------------------------------------
// ROW 3 — a type parameter named `OwningTask`.
//
// The same family, the other member: §36.6's owning-wrapper return rule
// ("a borrow may not be returned through the owning-type return
// `OwningTask<…>`") fired on the spelling. The type parameter is the
// parameter, and the owning-wrapper rule is about the built-in.
//
// ON THE BASE the program was REFUSED with that message.
// ---------------------------------------------------------------------------
BEZEL_TEST(task_typeparam_return_11548,
           owningtask_typeparam_return_admitted_2_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public class G<OwningTask> "
        "  public method Go(x: OwningTask): OwningTask "
        "    return x; "
        "  end Go; "
        "end G; "
        "public class Program "
        "  public static method Main(): int "
        "    using var g := new G<string>(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectPrinted(src, "ok");
}

// ---------------------------------------------------------------------------
// ROW 4 — a type parameter named `IEnumerable`.
//
// The iterable family of §36.6's mint-announcing types: the ownership layer
// also exempted a NON-OWNING iterable head from the owned-return rule, and
// that exemption read the spelling too — so a type parameter named
// `IEnumerable` was exempted as if it were the interface.
//
// ON THE BASE the program was REFUSED with §36.6's mint-announcing message:
// "a borrow may not be returned through the mint-announcing return
// `IEnumerable<…>` — an unmarked iterable return announces a deferred frame".
// ---------------------------------------------------------------------------
BEZEL_TEST(task_typeparam_return_11548,
           enumerable_typeparam_return_admitted_2_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public class G<IEnumerable> "
        "  public method Go(x: IEnumerable): IEnumerable "
        "    return x; "
        "  end Go; "
        "end G; "
        "public class Program "
        "  public static method Main(): int "
        "    using var g := new G<string>(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectPrinted(src, "ok");
}

// ---------------------------------------------------------------------------
// ROW 5 — the CALL side of the same defect: the §28.8 owned-sink guard.
//
// The four rows above pin the DECLARATION side (a type parameter named after
// a built-in in a return position must not be refused). This row pins the
// CALL side, where the defect was a DOUBLE FREE.
//
// `Go<Task>(x: Task): Task` returns its argument — a BORROW of the caller's
// binding — at every instantiation (§28.3's producers table, "Parameter `x`
// (no modifier) | Borrow (source: caller)"). So `Take(g.Go<Res>(c))`, where
// `Take` takes an `owned Res`, hands an `owned` sink a value the caller
// still owns: the sink disposes it AND the caller's own `using var c`
// disposes it again.
//
// §28.8: "an `owned` sink takes responsibility for disposing the value, but a
// borrow is owned elsewhere" — so the program must be REFUSED.
//
// ON THE BASE the program was refused at the DECLARATION instead (§36.6's
// Task-family message), and ON THE ROUND-1 TIP (#11548's declaration-side
// cure) it was ADMITTED and double-freed (MEASURED: a use-after-free under
// ASan, a segfault in the plain build). The row pins the §28.8 diagnostic
// itself, so it is RED on both.
//
// The twin — the same program with the type parameter named `T` — is refused
// with the SAME diagnostic, which is the point: the type parameter's NAME
// must not change the verdict. (The twin is a `corpus-candidates/` case, not
// a second gtest row: it is green on the base and would pin nothing.)
// ---------------------------------------------------------------------------
BEZEL_TEST(task_typeparam_return_11548,
           task_typeparam_call_owned_sink_refused_28_8) {
    const std::string src =
        "module M; "
        "import System; "
        "public class Res "
        "  private _n: int; "
        "  public constructor(n: int) _n := n; end constructor; "
        "  public method N(): int => _n; "
        "  destructor Console.WriteLine(\"D\"); end destructor; "
        "end Res; "
        "public class G "
        "  public method Go<Task>(x: Task): Task => x; "
        "end G; "
        "public class Program "
        "  public static method Take(owned x: Res): int "
        "    Console.WriteLine(x.N()); "
        "    return 0; "
        "  end Take; "
        "  public static method Main(): int "
        "    using var g := new G(); "
        "    using var c := new Res(1); "
        "    Take(g.Go<Res>(c)); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    const auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "a borrow cannot be passed where an `owned` value is required"));
}

// ---------------------------------------------------------------------------
// ROW 6 — the SPAN family: a type parameter named `ArraySpan`.
//
// The §9.7 span rule ("the returned span is rooted at parameter `x`") is
// about the built-in SPAN VIEWS (§4.14 / §4.15) — a span borrows the
// backing array, so returning one roots it at the parameter. A type
// parameter named `ArraySpan` is NOT a span view (§2.7 rule 1 shadows the
// always-available built-in), so the rule does not apply to it.
//
// ON THE BASE the program was REFUSED with that message.
// ---------------------------------------------------------------------------
BEZEL_TEST(task_typeparam_return_11548,
           arrayspan_typeparam_return_admitted_2_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public class G<ArraySpan> "
        "  public method Go(x: ArraySpan): ArraySpan "
        "    return x; "
        "  end Go; "
        "end G; "
        "public class Program "
        "  public static method Main(): int "
        "    using var g := new G<string>(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectPrinted(src, "ok");
}

// ---------------------------------------------------------------------------
// ROW 7 — the other span head: a type parameter named `Span`.
//
// ON THE BASE the program was REFUSED with §9.7's span-rooted message.
// ---------------------------------------------------------------------------
BEZEL_TEST(task_typeparam_return_11548,
           span_typeparam_return_admitted_2_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public class G<Span> "
        "  public method Go(x: Span): Span "
        "    return x; "
        "  end Go; "
        "end G; "
        "public class Program "
        "  public static method Main(): int "
        "    using var g := new G<string>(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectPrinted(src, "ok");
}

} // namespace