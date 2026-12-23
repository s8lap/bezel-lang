// #10047: a box owns the runtime-managed values its payload holds.
//
// spec §8.6 (v0.368): boxing a value makes "a heap-allocated wrapper" that
// holds the value. spec §28.9 *Held while referenced* (v0.368): a
// runtime-managed value is alive while something refers to it, and a box that
// holds a `string` refers to it. So a box read after the place its value came
// from has died still reads live strings, and gives them back when it dies.
//
// Before the fix the box held a byte copy: every program below read a string
// its dictionary had already freed.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) out += d.message + '\n';
    return out;
}

// The program printed `out` and exited normally, with no sanitizer report of
// any kind: no use after free, no leak (one box is made per iteration, 200 of
// them, so a reference the box keeps shows as one), no over-release.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// `o` is the box of the value a dictionary held; the dictionary dies at the
// end of its iteration, before `o` is read.
JitResult boxedDictionaryValue(const std::string& valueType,
                               const std::string& add) {
    return runAotChecked(
        "module P10047;\nimport System;\nimport System.Collections;\n"
        "record R(s: string, n: int);\n"
        "choice Shape\n  Text(s: string),\n  Num(n: int);\nend Shape;\n"
        "public class Program\n  public static method Main(): int\n"
        "    var o: Object := \"\";\n"
        "    for var i in 0..<200 do\n"
        "      var d := new Dictionary<int, " + valueType + ">();\n"
        "      " + add + "\n"
        "      o := d[1];\n"
        "    end for;\n"
        "    Console.WriteLine(o);\n"
        "    return 0;\n  end Main;\nend Program;\n");
}

}  // namespace

BEZEL_TEST(box_owns_payload_10047, record_outlives_its_source_spec_28_9) {
    expectClean(boxedDictionaryValue("R", "d.Add(1, new R($\"r{i}\", i));"),
                "R(s: r199, n: 199)\n");
}

BEZEL_TEST(box_owns_payload_10047, nullable_record_outlives_its_source_spec_8_6) {
    expectClean(boxedDictionaryValue("R?", "d.Add(1, new R($\"r{i}\", i));"),
                "R(s: r199, n: 199)\n");
}

BEZEL_TEST(box_owns_payload_10047, choice_outlives_its_source_spec_35_8) {
    expectClean(boxedDictionaryValue("Shape", "d.Add(1, Shape.Text($\"c{i}\"));"),
                "Shape.Text(s: c199)\n");
}

// The payload of a generic record holds what its instantiation holds (§14.1),
// also when the box is made inside a generic body.
BEZEL_TEST(box_owns_payload_10047, generic_record_outlives_its_source_spec_14_1) {
    expectClean(runAotChecked(R"BZL(module P10047G;
import System;
import System.Collections;
record G<T>(v: T, n: int);
public class Program
  static method First<T>(d: Dictionary<int, G<T>>): Object
    return d[1];
  end First;
  public static method Main(): int
    var o: Object := "";
    for var i in 0..<200 do
      var d := new Dictionary<int, G<string>>();
      d.Add(1, new G<string>($"g{i}", i));
      o := First<string>(d);
    end for;
    if o is G<string> then Console.WriteLine(o.v); end if;
    return 0;
  end Main;
end Program;
)BZL"), "g199\n");
}

// Two local records of one name are two types (§21.10), so each box gives back
// what its own record holds. Red when the payload owner is looked up under a
// name the two share: the second record's bytes are read as the first's.
BEZEL_TEST(box_owns_payload_10047, local_records_of_two_methods_spec_21_10) {
    expectClean(runAotChecked(R"BZL(module P10047L;
import System;
public class Program
  static method A(i: int): int
    record Lr(a: string, k: int);
    var o: Object := new Lr("lit", i);
    return o.ToString().Length;
  end A;
  static method B(i: int): int
    record Lr(k: int, a: string);
    var o: Object := new Lr(i, "lit");
    return o.ToString().Length;
  end B;
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do n := n + A(i) + B(i); end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZL"), "6980\n");
}

BEZEL_TEST(box_owns_payload_10047, local_records_of_two_blocks_spec_21_10) {
    expectClean(runAotChecked(R"BZL(module P10047B;
import System;
public class Program
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do
      do
        record Lr(n: int, m: int, a: string);
        var o: Object := new Lr(i, 1, "x");
        n := n + o.ToString().Length;
      end;
      do
        record Lr(a: string, b: string);
        var o: Object := new Lr("y", "z");
        n := n + o.ToString().Length;
      end;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZL"), "7090\n");
}
