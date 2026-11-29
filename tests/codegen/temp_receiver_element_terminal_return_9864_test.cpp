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
// Rows go through `runAotChecked` (generated-code ASan); every row loops 200x.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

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
