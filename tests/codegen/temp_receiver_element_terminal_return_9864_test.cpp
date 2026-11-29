// Regression tests for issue #9864 -- the follow-up to #9851: a stdlib §5
// ELEMENT terminal over an unbound temporary receiver of a user class
// implementing `IEnumerable<T>`, whose result is RETURNED
// (`return new SGen(v).First();`), yielded, iterated or matched, read the
// element after the receiver was discharged.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §28.3.11 *Unbound owned temporaries* (v0.360): such a temporary "is
//     disposed at the end of the full expression in which it is produced,
//     after every use of it within that expression has completed".
//   * spec §28.3.11 *The return slot* (v0.360): the return slot is
//     "established on the cleanup stack at the `return` statement, after the
//     operand's evaluation and before the scope's cleanups run"; it takes its
//     own reference to the value (§28.9) -- a use within the operand's full
//     expression.
//   * spec §28.3.11 *The full expression boundary* / §29.2: a `for` source's
//     full expression includes its desugared `__source` binding; a
//     `yield return` operand's includes its `Current` store.
//   * K8.3, §28.3.11 *`case` scrutinees extend the boundary*: "the
//     scrutinee's full expression is the entire `case` construct", in
//     statement position as well.
//   * stdlib §5 (v0.360): `First` / `Last` / ... return "the element, sourced
//     from the receiver".
//
// THE DEFECT (MEASURED on r30-c1 under ASan, 200 iterations): a
// heap-use-after-free in every position below. #9851 held the K8 flush past a
// declaration's / assignment's store, but a `return` (block, arrow, lambda,
// in a `try`/`finally`), a `yield return`, a `for` source and a `case`
// statement scrutinee still flushed when the operand's lowerExpr returned,
// so the temporary's string (its last reference was the receiver's) was freed
// before the return slot / `Current` / `__source` / arm took its reference.
//
// THE FIX: each of those faces holds the K8 boundary for its operand
// (`Emitter::K8BoundaryHold`) and flushes it after its consumer's reference
// is taken; a `case` statement re-arms the scrutinee's class temporaries for
// every edge out of the construct and discharges them at its completion.
//
// THE FIX-FORWARD (review r43-rev-c281-9864, MEASURED on the first fix): an
// ITERATOR suspended at a `yield` inside a `case` arm and then ABANDONED left
// the scrutinee's temporary undisposed -- the §29.7 abandonment snapshot at
// the `yield` enrolled only entries whose slot is a named local, and the
// construct-extended temporary's slot is a frame spill field. The base
// discharged the temporary at the scrutinee's end, so this shape was clean
// there: a regression of the first fix, pinned by the `iterator_case_*`
// rows below (spec §29.7 "as if the body had exited at the suspension
// point", K8.3, v0.360). Those rows also assert LeakSanitizer counted nothing.
//
// Rows go through `runAotChecked` (generated-code ASan); every row loops 200x.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::runAotChecked;

namespace {

// A user `IEnumerable<string>` yielding its `_v` `_n` times, and a user
// `IEnumerable<Box>` yielding its owned `_b` twice.
const std::string kSources =
    "module Conf;\n"
    "public class SEn: IEnumerator<string>\n"
    "  private _i: int := 0;\n"
    "  private _n: int;\n"
    "  private _v: string;\n"
    "  public constructor(v: string, n: int) _v := v; _n := n; end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    if _i >= _n then return false; end;\n"
    "    _i := _i + 1;\n"
    "    return true;\n"
    "  end MoveNext;\n"
    "  public property Current: string => _v;\n"
    "end SEn;\n"
    "public class SGen: IEnumerable<string>\n"
    "  private _v: string;\n"
    "  private _n: int;\n"
    "  public constructor(v: string, n: int) _v := v; _n := n; end constructor;\n"
    "  public method GetEnumerator(): owned IEnumerator<string>\n"
    "    return new SEn(_v, _n);\n"
    "  end GetEnumerator;\n"
    "end SGen;\n"
    "public class Box\n"
    "  public Name: string;\n"
    "  public constructor(n: string) Name := n; end constructor;\n"
    "end Box;\n"
    "public class BEn: IEnumerator<Box>\n"
    "  private _i: int := 0;\n"
    "  private _b: Box;\n"
    "  public constructor(b: Box) _b := b; end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    if _i >= 2 then return false; end;\n"
    "    _i := _i + 1;\n"
    "    return true;\n"
    "  end MoveNext;\n"
    "  public property Current: Box => _b;\n"
    "end BEn;\n"
    "public class BGen: IEnumerable<Box>\n"
    "  private owned _b: Box;\n"
    "  public constructor(v: string) _b := new Box(v); end constructor;\n"
    "  public method GetEnumerator(): owned IEnumerator<Box>\n"
    "    return new BEn(_b);\n"
    "  end GetEnumerator;\n"
    "end BGen;\n";

// Destructor-counted generators for the abandonment rows: every `CGen` /
// `CBGen` constructed must be disposed exactly once (`Ctr.New = Ctr.Del`).
const std::string kCounted =
    "public class Ctr\n"
    "  public static New: int := 0;\n"
    "  public static Del: int := 0;\n"
    "end Ctr;\n"
    "public class CGen: IEnumerable<string>\n"
    "  private _v: string;\n"
    "  private _n: int;\n"
    "  public constructor(v: string, n: int) _v := v; _n := n; "
    "Ctr.New := Ctr.New + 1; end constructor;\n"
    "  public method GetEnumerator(): owned IEnumerator<string>\n"
    "    return new SEn(_v, _n);\n"
    "  end GetEnumerator;\n"
    "  destructor\n"
    "    Ctr.Del := Ctr.Del + 1;\n"
    "  end destructor;\n"
    "end CGen;\n"
    "public class CBGen: IEnumerable<Box>\n"
    "  private owned _b: Box;\n"
    "  public constructor(v: string) _b := new Box(v); "
    "Ctr.New := Ctr.New + 1; end constructor;\n"
    "  public method GetEnumerator(): owned IEnumerator<Box>\n"
    "    return new BEn(_b);\n"
    "  end GetEnumerator;\n"
    "  destructor\n"
    "    Ctr.Del := Ctr.Del + 1;\n"
    "  end destructor;\n"
    "end CBGen;\n";

// `pre` runs before the 200-iteration loop, `body` inside it (`i` is the
// counter, `acc` the accumulator printed at the end).
std::string prog(const std::string& members, const std::string& body,
                 const std::string& pre = "") {
    return kSources + "public class Program\n" + members +
           "  public static method Main(): int\n"
           "    var acc := 0;\n" + pre +
           "    for var i in 0..<200 do\n" + body +
           "    end for;\n"
           "    Console.WriteLine(acc);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectClean(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The counted form of `prog`: the program also prints `Ctr.New Ctr.Del`.
// `async` makes Main an async method (for an async iterator consumer).
std::string progCounted(const std::string& members, const std::string& body,
                        bool async = false) {
    return kSources + kCounted + "public class Program\n" + members +
           (async ? "  public static async method Main(): Task<int>\n"
                  : "  public static method Main(): int\n") +
           "    var acc := 0;\n"
           "    for var i in 0..<200 do\n" + body +
           "    end for;\n"
           "    Console.WriteLine(acc);\n"
           "    Console.WriteLine($\"{Ctr.New} {Ctr.Del}\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// expectClean plus the leak oracle: LeakSanitizer prints a SUMMARY only on a
// leak, so no summary and no LeakSanitizer error means nothing leaked.
void expectNoLeak(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    unsigned long long bytes = 0, allocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_FALSE(sawSummary);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// sum over i in 0..<200 of the length of "<c>" + i.ToString(): 1 + digits.
// digits: 10 one-digit, 90 two-digit, 100 three-digit = 10+180+300 = 490.
constexpr int kOneTag = 200 + 490;

std::string times(int n) { return std::to_string(n * kOneTag) + "\n"; }

}  // namespace

// The issue's own repro: a block-bodied `return` of the element, `First` and
// `Last`.
BEZEL_TEST(temp_receiver_element_terminal_return_9864, issue_repro_block_return) {
    expectClean(
        prog("  public static method Get(i: int): string\n"
             "    return new SGen(\"r\" + i.ToString(), 2).First();\n"
             "  end Get;\n"
             "  public static method GetL(i: int): string\n"
             "    return new SGen(\"l\" + i.ToString(), 2).Last();\n"
             "  end GetL;\n",
             "      acc := acc + Get(i).Length + GetL(i).Length;\n"),
        times(2));
}

// An arrow-bodied method -- static and instance (§22.2: `=> expression`
// replaces the block, so it is the method's `return` operand).
BEZEL_TEST(temp_receiver_element_terminal_return_9864, arrow_body_static_and_instance) {
    expectClean(
        prog("  public P: string := \"p\";\n"
             "  public static method Get(i: int): string => "
             "new SGen(\"r\" + i.ToString(), 2).First();\n"
             "  public method GetI(i: int): string => "
             "new SGen(this.P + i.ToString(), 2).First();\n",
             "      acc := acc + Get(i).Length + pr.GetI(i).Length;\n",
             "    var pr := new Program();\n"),
        times(2));
}

// A `return` routed through an enclosing `finally` (§28.3.11's return slot is
// established before the scope's cleanups, the `finally` among them).
BEZEL_TEST(temp_receiver_element_terminal_return_9864, return_inside_try_finally) {
    expectClean(
        prog("  public static N: int := 0;\n"
             "  public static method Get(i: int): string\n"
             "    try\n"
             "      return new SGen(\"t\" + i.ToString(), 2).First();\n"
             "    finally\n"
             "      Program.N := Program.N + 1;\n"
             "    end try;\n"
             "  end Get;\n",
             "      acc := acc + Get(i).Length;\n"),
        times(1));
}

// A lambda's `return`: block body, expression body, and an expression-bodied
// lambda nested inside a method's `return` operand.
BEZEL_TEST(temp_receiver_element_terminal_return_9864, lambda_returns) {
    expectClean(
        prog("  public static method Apply(f: (int) -> string, k: int): string\n"
             "    return f(k);\n"
             "  end Apply;\n"
             "  public static method Get(i: int): string\n"
             "    return Apply(lambda(k: int): string => "
             "new SGen(\"n\" + k.ToString(), 2).First(), i);\n"
             "  end Get;\n",
             "      var f := lambda(k: int): string => do return "
             "new SGen(\"b\" + k.ToString(), 2).First(); end;\n"
             "      var g := lambda(k: int): string => "
             "new SGen(\"e\" + k.ToString(), 2).First();\n"
             "      acc := acc + f(i).Length + g(i).Length + Get(i).Length;\n"),
        times(3));
}

// A class element: the returned `string` is a field of the element, and the
// element is the temporary's owned field -- block return and arrow.
BEZEL_TEST(temp_receiver_element_terminal_return_9864, class_element_field_return) {
    expectClean(
        prog("  public static method Get(i: int): string\n"
             "    return new BGen(\"b\" + i.ToString()).First().Name;\n"
             "  end Get;\n"
             "  public static method GetA(i: int): string => "
             "new BGen(\"a\" + i.ToString()).Last().Name;\n",
             "      acc := acc + Get(i).Length + GetA(i).Length;\n"),
        times(2));
}

// `yield return` of the element: `string`, `string?` and a class element's
// field. The `Current` store is inside the operand's full expression.
BEZEL_TEST(temp_receiver_element_terminal_return_9864, yield_return) {
    expectClean(
        prog("  public static method Each(): IEnumerable<string>\n"
             "    for var i in 0..<200 do\n"
             "      yield return new SGen(\"y\" + i.ToString(), 2).First();\n"
             "    end for;\n"
             "  end Each;\n"
             "  public static method EachN(): IEnumerable<string?>\n"
             "    for var i in 0..<200 do\n"
             "      yield return new SGen(\"n\" + i.ToString(), 2).FirstOrNull();\n"
             "    end for;\n"
             "  end EachN;\n"
             "  public static method EachB(): IEnumerable<string>\n"
             "    for var i in 0..<200 do\n"
             "      yield return new BGen(\"b\" + i.ToString()).First().Name;\n"
             "    end for;\n"
             "  end EachB;\n",
             "",
             "    for var s in Each() do acc := acc + s.Length; end for;\n"
             "    for var s in EachN() do acc := acc + s!.Length; end for;\n"
             "    for var s in EachB() do acc := acc + s.Length; end for;\n"),
        times(3));
}

// A `for` source: §29.2's `__source` binding is inside the source's full
// expression.
BEZEL_TEST(temp_receiver_element_terminal_return_9864, for_source) {
    expectClean(
        prog("",
             "      for var c in new SGen(\"h\" + i.ToString(), 2).First() do\n"
             "        acc := acc + 1;\n"
             "      end for;\n"),
        times(1));
}

// A `case` statement scrutinee (K8.3: the boundary is the whole construct):
// a binding arm, constant string arms, a class element's field.
BEZEL_TEST(temp_receiver_element_terminal_return_9864, case_statement_scrutinee) {
    // "k0"/"k1"/"k2" by i mod 3: 67 * 10 + 67 * 20 + 66 * 30 = 3990.
    expectClean(
        prog("",
             "      case new SGen(\"c\" + i.ToString(), 2).First() of\n"
             "        var s => acc := acc + s.Length\n"
             "      end case;\n"
             "      case new BGen(\"d\" + i.ToString()).First().Name of\n"
             "        var s => acc := acc + s.Length\n"
             "      end case;\n"
             "      case new SGen(\"k\" + (i mod 3).ToString(), 2).First() of\n"
             "        \"k0\" => acc := acc + 10,\n"
             "        \"k1\" => acc := acc + 20,\n"
             "        _ => acc := acc + 30\n"
             "      end case;\n"),
        std::to_string(2 * kOneTag + 3990) + "\n");
}

// Leaving the `case` construct from an arm -- `return`, `break` and a throw:
// the scrutinee's temporary is disposed exactly once on each edge.
BEZEL_TEST(temp_receiver_element_terminal_return_9864, case_statement_arm_exits) {
    expectClean(
        prog("  public static method Get(i: int): int\n"
             "    case new SGen(\"c\" + i.ToString(), 2).First() of\n"
             "      var s => do return s.Length; end\n"
             "    end case;\n"
             "    return 0;\n"
             "  end Get;\n",
             "      acc := acc + Get(i);\n"
             "      while true do\n"
             "        case new SGen(\"w\" + i.ToString(), 2).First() of\n"
             "          var s => do acc := acc + s.Length; break; end\n"
             "        end case;\n"
             "      end while;\n"
             "      try\n"
             "        case new SGen(\"x\" + i.ToString(), 2).First() of\n"
             "          var s => do acc := acc + s.Length; "
             "throw new InvalidOperationException(s); end\n"
             "        end case;\n"
             "      catch InvalidOperationException => acc := acc + 1;\n"
             "      end try;\n"),
        std::to_string(3 * kOneTag + 200) + "\n");
}

// Control (base-green): the receiver bound to a named local is disposed at
// its scope's end, after the `return` took its reference.
BEZEL_TEST(temp_receiver_element_terminal_return_9864, control_named_local_receiver) {
    expectClean(
        prog("  public static method Get(i: int): string\n"
             "    var g := new SGen(\"n\" + i.ToString(), 2);\n"
             "    return g.First();\n"
             "  end Get;\n",
             "      acc := acc + Get(i).Length;\n"),
        times(1));
}

// ---- fix-forward: an iterator abandoned inside a `case` arm (§29.7) ----

// The review's minimal repro (probes/min/m1.bzl): the enumeration is
// abandoned (`break`) while suspended at the first `yield` in an arm. One
// SGen per abandonment leaked on the first fix; the base was clean.
BEZEL_TEST(temp_receiver_element_terminal_return_9864,
           iterator_case_abandoned_in_arm_spec_29_7) {
    expectNoLeak(
        prog("  public static method Each(): IEnumerable<string>\n"
             "    for var i in 0..<200 do\n"
             "      case new SGen(\"y\" + i.ToString(), 2).First().Length of\n"
             "        2 => do yield return \"a\"; yield return \"b\"; end,\n"
             "        _ => do yield return \"c\"; end\n"
             "      end case;\n"
             "    end for;\n"
             "  end Each;\n",
             "      for var s in Each() do acc := acc + s.Length; break; end for;\n"),
        "200\n");
}

// The review's n8: the scrutinee is a class element's field, and the
// consumer abandons at the arm's second `yield`.
BEZEL_TEST(temp_receiver_element_terminal_return_9864,
           iterator_case_class_element_field_abandoned_spec_29_7) {
    // Each round yields "y<i>".Length = 2 for i = 0, then 1, then stops.
    expectNoLeak(
        progCounted(
            "  public static method Each(): IEnumerable<int>\n"
            "    for var i in 0..<200 do\n"
            "      case new CBGen(\"y\" + i.ToString()).First().Name of\n"
            "        var s => do yield return s.Length; yield return 1; end\n"
            "      end case;\n"
            "    end for;\n"
            "  end Each;\n",
            "      var k := 0;\n"
            "      for var s in Each() do k := k + 1; if k = 3 then break; end; "
            "acc := acc + s; end for;\n"),
        "600\n400 400\n");
}

// Twins: a nested `case` (abandoned at the inner arm's `yield` and at the
// outer arm's), an arm whose `yield` sits in a `for` over a temporary's
// element (#9864's `__source` reference), and an arm that yields an element
// of a second temporary (#9864's `Current` reference).
BEZEL_TEST(temp_receiver_element_terminal_return_9864,
           iterator_case_nested_and_extra_reference_arms_abandoned_spec_29_7) {
    expectNoLeak(
        progCounted(
            "  public static method Nested(): IEnumerable<string>\n"
            "    for var i in 0..<200 do\n"
            "      case new CGen(\"y\" + i.ToString(), 2).First().Length of\n"
            "        2 => do\n"
            "          case new CGen(\"z\" + i.ToString(), 1).First().Length of\n"
            "            2 => do yield return \"a\"; yield return \"b\"; end,\n"
            "            _ => do yield return \"c\"; end\n"
            "          end case;\n"
            "          yield return \"d\";\n"
            "        end,\n"
            "        _ => do yield return \"e\"; end\n"
            "      end case;\n"
            "    end for;\n"
            "  end Nested;\n"
            "  public static method ForArm(): IEnumerable<string>\n"
            "    for var i in 0..<200 do\n"
            "      case new CGen(\"y\" + i.ToString(), 2).First().Length of\n"
            "        2 => do\n"
            "          for var c in new CGen(\"w\" + i.ToString(), 1).First() do "
            "yield return \"a\"; end for;\n"
            "        end,\n"
            "        _ => do yield return \"c\"; end\n"
            "      end case;\n"
            "    end for;\n"
            "  end ForArm;\n"
            "  public static method YieldArm(): IEnumerable<string>\n"
            "    for var i in 0..<200 do\n"
            "      case new CGen(\"y\" + i.ToString(), 2).First() of\n"
            "        var s => do yield return new CGen(s + \"!\", 1).First(); "
            "yield return s; end\n"
            "      end case;\n"
            "    end for;\n"
            "  end YieldArm;\n",
            // Nested: "a" then "a","b"... first round 1, second round (k=3
            // breaks) "a"+"b" = 2; ForArm 1; YieldArm "y0!" = 3.
            "      for var s in Nested() do acc := acc + s.Length; break; end for;\n"
            "      var k := 0;\n"
            "      for var s in Nested() do k := k + 1; if k = 3 then break; end; "
            "acc := acc + s.Length; end for;\n"
            "      for var s in ForArm() do acc := acc + s.Length; break; end for;\n"
            "      for var s in YieldArm() do acc := acc + s.Length; break; end for;\n"),
        "1400\n1600 1600\n");
}

// Twins: a `yield break` in the arm (abandoned at the `yield` before it, or
// completed through it), constant-string arms, and an enumerator driven by
// hand -- abandoned after one MoveNext, and never advanced at all.
BEZEL_TEST(temp_receiver_element_terminal_return_9864,
           iterator_case_yield_break_string_arms_and_manual_enumerator_spec_29_7) {
    expectNoLeak(
        progCounted(
            "  public static method Brk(n: int): IEnumerable<string>\n"
            "    for var i in 0..<200 do\n"
            "      case new CGen(\"y\" + i.ToString(), 2).First().Length of\n"
            "        2 => do yield return \"a\"; if i = n then yield break; end; "
            "yield return \"b\"; end,\n"
            "        _ => do yield return \"c\"; end\n"
            "      end case;\n"
            "    end for;\n"
            "  end Brk;\n"
            "  public static method Str(): IEnumerable<string>\n"
            "    for var i in 0..<200 do\n"
            "      case new CGen(\"y\" + i.ToString(), 2).First() of\n"
            "        \"y0\" => do yield return \"a\"; yield return \"b\"; end,\n"
            "        _ => do yield return \"c\"; yield return \"d\"; end\n"
            "      end case;\n"
            "    end for;\n"
            "  end Str;\n"
            "  public static method One(): IEnumerable<string>\n"
            "    case new CGen(\"y\", 2).First().Length of\n"
            "      1 => do yield return \"a\"; yield return \"b\"; end,\n"
            "      _ => do yield return \"c\"; end\n"
            "    end case;\n"
            "  end One;\n",
            "      var k := 0;\n"
            "      for var s in Brk(i mod 3) do k := k + 1; if k = 2 then break; end; "
            "acc := acc + s.Length; end for;\n"
            "      for var s in Str() do acc := acc + s.Length; break; end for;\n"
            "      using var en := One().GetEnumerator();\n"
            "      if en.MoveNext() then acc := acc + en.Current.Length; end;\n"
            "      using var en2 := One().GetEnumerator();\n"),
        "600\n600 600\n");
}

// An ASYNC iterator abandoned at a `yield` inside a `case` arm: its Dispose
// replays the same §29.7 snapshot.
BEZEL_TEST(temp_receiver_element_terminal_return_9864,
           async_iterator_case_abandoned_in_arm_spec_29_7) {
    expectNoLeak(
        progCounted(
            "  public static async method Each(): IAsyncEnumerable<string>\n"
            "    for var i in 0..<200 do\n"
            "      case new CGen(\"y\" + i.ToString(), 2).First().Length of\n"
            "        2 => do yield return \"a\"; yield return \"b\"; end,\n"
            "        _ => do yield return \"c\"; end\n"
            "      end case;\n"
            "    end for;\n"
            "  end Each;\n",
            "      await for var s in Each() do acc := acc + s.Length; break; end;\n",
            /*async=*/true),
        "200\n200 200\n");
}

// Control (exactly once): the enumeration is abandoned at a `yield` AFTER
// the `case` construct completed, where the snapshot still names the
// temporary's slot. The completion nulled it, so Dispose must not dispose it
// again; an arm without any `yield` is the same.
BEZEL_TEST(temp_receiver_element_terminal_return_9864,
           control_iterator_abandoned_after_case_completed) {
    expectNoLeak(
        progCounted(
            "  public static method After(): IEnumerable<string>\n"
            "    for var i in 0..<200 do\n"
            "      case new CGen(\"y\" + i.ToString(), 2).First().Length of\n"
            "        2 => do yield return \"a\"; end,\n"
            "        _ => do yield return \"c\"; end\n"
            "      end case;\n"
            "      yield return \"zz\";\n"
            "    end for;\n"
            "  end After;\n"
            "  public static method NoYield(): IEnumerable<string>\n"
            "    for var i in 0..<200 do\n"
            "      var t := 0;\n"
            "      case new CGen(\"y\" + i.ToString(), 2).First().Length of\n"
            "        2 => t := 1,\n"
            "        _ => t := 2\n"
            "      end case;\n"
            "      yield return \"zzz\";\n"
            "    end for;\n"
            "  end NoYield;\n",
            "      var k := 0;\n"
            "      for var s in After() do k := k + 1; acc := acc + s.Length; "
            "if k = 2 then break; end; end for;\n"
            "      for var s in NoYield() do acc := acc + s.Length; break; end for;\n"),
        "1200\n400 400\n");
}
