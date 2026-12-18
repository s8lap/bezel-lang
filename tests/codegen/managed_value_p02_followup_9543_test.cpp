// #9543 design note step P0.2 follow-up (§28.3.11 and K8, §28.9, v0.363): the
// two memory-safety fixes P0.2 made without a row (rev-p02 review, findings A
// and B). Each row is red on the parent of the commit that fixed it and green on
// the tip.
//
// THE RULE. §28.3.11 (v0.363): an unbound temporary "is disposed at the end of
// the full expression in which it is produced, after every use of it within that
// expression has completed", and §28.9 (v0.363) frees a trivial-dispose instance
// at "the K8 boundary for unbound temporaries". K8 (§28.3, v0.363) lists "a
// constructor's base(…)/this(…) chaining clause (§12.8)" as a full expression.
// An `await` inside a full expression does not end it: a temporary produced
// before the `await` is disposed after it, on the resumed invocation.
//
// FINDING A (rows 1-2, fixed by "Allocate every cleanup slot through
// allocCleanupSlot", P0.2 step 1). In an async body, the cleanup slot of a range
// receiver's materialised array and of a fresh array used as an indexer receiver
// was an entry alloca that never reached the frame, and the frame-self path
// skips its null store. After the resume the K8 disposal read a stack slot of the
// NEW activation. MEASURED with the parent's compiler, runAot (no sanitizer):
// row 1 SIGSEGV (exit 139), row 2 "free(): double free detected in tcache 2"
// (exit 134). Green (39800 / 20298) once the slot is a frame field.
//
// FINDING B (rows 3-4, fixed by "Open a root cleanup scope for a full expression
// no scope encloses", P0.2 step 2). A chaining clause whose closure argument is an
// `if` join or a `??` join, reached through a two-level chain (E -> D -> B).
// Before the root scope each argument flushed its own loose temporaries and kept
// only a temporary that owned the argument's value; a join's value is owned by
// neither arm's temporary, so both arms' closures were released before the chain
// call read the join (a use-after-free). MEASURED with the parent's compiler,
// runAot: row 3 prints 1800 instead of 1300 (the freed cell's reused memory),
// row 4 SIGSEGV (exit 139). Green with the root scope: the arm temporaries live to
// the chain call, the end of the chaining clause's full expression.
//
// ORACLE. runAot (the AOT path, no JIT): exit code 0 and the exact stdout, both
// traced below from the spec, so a wrong value or a crash is red. The programs are
// the reviewer's probes verbatim (r44-w10/rev-p02-probes/p11a, p11b, p7a, p7b).

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

// Row 1 (finding A, range receiver). Each iteration adds (1..i).Cnt() = i and
// await Later(i) = i: 2 * (1 + ... + 199) = 39800.
BEZEL_TEST(codegen_managed_value_p02_followup_9543,
           async_range_receiver_temp_held_across_await_spec_28_3_11) {
    const std::string source =
        "module P;\n"
        "extension IEnumerable<T>\n"
        "  public method Cnt(): int\n"
        "    var n := 0;\n"
        "    for var x in this do n := n + 1; end for;\n"
        "    return n;\n"
        "  end Cnt;\n"
        "end;\n"
        "public class C\n"
        "  private static async method Later(i: int): Task<int>\n"
        "    await Task.Delay(1);\n"
        "    return i;\n"
        "  end Later;\n"
        "  private static method Arr(n: int): owned Array<int>\n"
        "    return [n, n + 1, n + 2];\n"
        "  end Arr;\n"
        "  private static async method Run(n: int): Task<int>\n"
        "    var t := 0;\n"
        "    var i := 1;\n"
        "    while i < n do\n"
        "      t := t + (1..i).Cnt() + await C.Later(i);\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return t;\n"
        "  end Run;\n"
        "  public static async method Main(): Task<int>\n"
        "    var r := await C.Run(200);\n"
        "    Console.WriteLine(r);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    auto r = runAot(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("39800\n"));
}

// Row 2 (finding A, fresh array as an indexer receiver). Each iteration adds
// Arr(i)[1] = i + 1 and await Later(1) = 1: (1 + ... + 199) + 2 * 199 = 20298.
BEZEL_TEST(codegen_managed_value_p02_followup_9543,
           async_fresh_array_receiver_temp_held_across_await_spec_28_3_11) {
    const std::string source =
        "module P;\n"
        "extension IEnumerable<T>\n"
        "  public method Cnt(): int\n"
        "    var n := 0;\n"
        "    for var x in this do n := n + 1; end for;\n"
        "    return n;\n"
        "  end Cnt;\n"
        "end;\n"
        "public class C\n"
        "  private static async method Later(i: int): Task<int>\n"
        "    await Task.Delay(1);\n"
        "    return i;\n"
        "  end Later;\n"
        "  private static method Arr(n: int): owned Array<int>\n"
        "    return [n, n + 1, n + 2];\n"
        "  end Arr;\n"
        "  private static async method Run(n: int): Task<int>\n"
        "    var t := 0;\n"
        "    var i := 1;\n"
        "    while i < n do\n"
        "      t := t + C.Arr(i)[1] + await C.Later(1);\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return t;\n"
        "  end Run;\n"
        "  public static async method Main(): Task<int>\n"
        "    var r := await C.Run(200);\n"
        "    Console.WriteLine(r);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    auto r = runAot(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("20298\n"));
}

// Row 3 (finding B, `if` join). D(k), k = i mod 2: f() is Mk(k)() = 2 for k = 1
// and Mk(0)() = 1 for k = 0, g() = Mk(3)() = 4, "q".Length = 1, so V = 7 or 6;
// 100 of each = 1300.
BEZEL_TEST(codegen_managed_value_p02_followup_9543,
           chain_clause_if_join_closure_argument_lives_to_the_call_spec_28_3_11) {
    const std::string source =
        "module P;\n"
        "public class B\n"
        "  public V: int := 0;\n"
        "  public constructor(f: () -> int, g: () -> int, s: string)\n"
        "    V := f() + g() + s.Length;\n"
        "  end constructor;\n"
        "end B;\n"
        "public class D: B\n"
        "  public static method Mk(n: int): () -> int\n"
        "    return lambda() => n + 1;\n"
        "  end Mk;\n"
        "  public static method MkOrNull(n: int): (() -> int)?\n"
        "    if n > 2 then return null; end if;\n"
        "    return lambda() => n + 10;\n"
        "  end MkOrNull;\n"
        "  public constructor(k: int) base((if k > 0 then D.Mk(k) else D.Mk(0)), D.Mk(3), \"q\");\n"
        "  end constructor;\n"
        "end D;\n"
        "public class E: D\n"
        "  public constructor(k: int) base(k mod 2);\n"
        "  end constructor;\n"
        "end E;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var e := new E(i);\n"
        "      t := t + e.V;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    auto r = runAot(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1300\n"));
}

// Row 4 (finding B, `??` join). k = 0: Mk(0)() = 1, MkOrNull(2) is the lambda
// returning 12, V = 1 + 12 + 1 = 14; k = 1: Mk(1)() = 2, MkOrNull(3) is null so
// Mk(3)() = 4, V = 2 + 4 + 1 = 7; 100 * (14 + 7) = 2100.
BEZEL_TEST(codegen_managed_value_p02_followup_9543,
           chain_clause_coalesce_join_closure_argument_lives_to_the_call_spec_28_3_11) {
    const std::string source =
        "module P;\n"
        "public class B\n"
        "  public V: int := 0;\n"
        "  public constructor(f: () -> int, g: () -> int, s: string)\n"
        "    V := f() + g() + s.Length;\n"
        "  end constructor;\n"
        "end B;\n"
        "public class D: B\n"
        "  public static method Mk(n: int): () -> int\n"
        "    return lambda() => n + 1;\n"
        "  end Mk;\n"
        "  public static method MkOrNull(n: int): (() -> int)?\n"
        "    if n > 2 then return null; end if;\n"
        "    return lambda() => n + 10;\n"
        "  end MkOrNull;\n"
        "  public constructor(k: int) base(D.Mk(k), D.MkOrNull(k + 2) ?? D.Mk(3), \"q\");\n"
        "  end constructor;\n"
        "end D;\n"
        "public class E: D\n"
        "  public constructor(k: int) base(k mod 2);\n"
        "  end constructor;\n"
        "end E;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var e := new E(i);\n"
        "      t := t + e.V;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    auto r = runAot(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2100\n"));
}
