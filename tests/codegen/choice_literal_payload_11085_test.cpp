// fix #11085 (§35.3 / §15.4, v0.377): a collection literal as a payload of a
// choice case is built at the payload's declared type.
//
// THE RULES.
//   §15.4: "A collection literal has no standalone type. It is well-typed only
//     in a context that provides the target type"; inline arrays and the heap
//     collections are such targets.
//   §35.3: a case is constructed from the arguments for its payloads.
//   §37.8: a `string` slot holds a reference of its own.
//
// THE DEFECT. The case constructor lowered the literal without a target, got no
// value, and left the payload undefined.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

// The checked leg ran, the program exited 0 with exactly `out`, and no
// sanitizer reported anything (a report makes `ran` false).
void expectClean(const std::string& source, const std::string& out) {
    const JitResult r = runAotChecked(source);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// #11085, the issue's program. Base: SEGV.
BEZEL_TEST(choice_literal_payload_11085, issue_program_string_elements_spec_35_3) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public choice QA
  Arr(Xs: [2]string),
  None;
end QA;
public class Program
  public static method Main(): int
    var b := QA.Arr(["abc", "k"]);
    Console.WriteLine((case b of QA.Arr(xs) => xs[0], QA.None => "none"));
    return 0;
  end Main;
end Program;
)", "abc\n");
}

// Each element is converted to the element type (§5.1), also through a named
// argument, a generic payload and a bare case of a declared result.
// Base: other numbers on every run.
BEZEL_TEST(choice_literal_payload_11085, element_conversions_and_spellings_spec_15_4) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public choice Q
  L(Xs: [2]long),
  D(Xs: [2]double, N: int),
  I(Xs: [2]int?);
end Q;
public choice G<T>
  Arr(Xs: T),
  None;
end G;
public class Program
  static method Mk(k: int): Q
    return L([k, 5000000000L]);
  end Mk;
  static method Show(q: Q)
    case q of
      Q.L(a) => Console.WriteLine($"{a[0]},{a[1]}"),
      Q.D(a, n) => Console.WriteLine($"{a[0]},{a[1]},{n}"),
      Q.I(a) => Console.WriteLine($"{a[0] ?? -1},{a[1] ?? -1}")
    end case;
  end Show;
  public static method Main(): int
    Show(Mk(7));
    Show(Q.D(N := 3, Xs := [7, 1.5]));
    Show(Q.I([7, null]));
    var g := G<[2]int>.Arr([4, 5]);
    case g of
      Arr(a) => Console.WriteLine($"{a[0]},{a[1]}"),
      None => Console.WriteLine("none")
    end case;
    return 0;
  end Main;
end Program;
)", "7,5000000000\n7,1.5,3\n7,-1\n4,5\n");
}

// A heap collection payload owns the collection made for it (§28.8).
// Base: SEGV.
BEZEL_TEST(choice_literal_payload_11085, owned_array_payload_spec_35_3) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public choice Q
  Arr(owned Xs: Array<int>, N: int),
  None;
end Q;
public class Program
  static method Run(k: int): int
    var b := Q.Arr([k, 2], 1);
    return (case b of Q.Arr(a, n) => a[0] + a[1] + n, Q.None => 0);
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do
      t := t + Run(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)", "20500\n");
}

// The payload keeps its strings when the local and the field they came from are
// written again. Leak checking is off: a choice does not yet release the
// strings of an inline-array payload, also when the array is a local first.
// Base: SEGV. Red too when the literal stores the strings without a reference.
BEZEL_TEST(choice_literal_payload_11085, payload_owns_borrowed_strings_spec_28_9) {
    const JitResult r = runAotCheckedLenient(R"(
module M;
import System;
import System.Collections.Generic;
public choice Q
  Arr(Xs: [2]string),
  None;
end Q;
public class H
  public V: string := "a";
end H;
public class Program
  static method Run(k: int): int
    using var h := new H();
    h.V := "ab" + k.ToString();
    var s := "cde" + k.ToString();
    var b := Q.Arr([h.V, s]);
    h.V := "z" + k.ToString();
    s := "y" + k.ToString();
    return (case b of Q.Arr(a) => (if a[0].StartsWith("ab") and a[1].StartsWith("cde") then 1 else 0), Q.None => 0);
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do
      t := t + Run(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// A generic body names the payload's element type by its own parameter: `U`
// where the choice declares `T`. The literal is built at the payload type of
// the instantiation being constructed (§14.1), in a method and in a class.
// Base: garbage. Red too when the payload type is read from `G<U>`: the
// `Array<U>` literal then stores 32-bit elements.
std::string genericBody(const std::string& type, const std::string& value) {
    return R"(
module M;
import System;
import System.Collections.Generic;
public choice G<T>
  A(owned X: Array<T>),
  N;
end G;
public choice H<T>
  A(X: [2]T),
  N;
end H;
public class Bx<U>
  public method Mk(a: U): G<U>
    return A([a, a]);
  end Mk;
  public method In(a: U): H<U>
    return A([a, a]);
  end In;
end Bx;
public class Program
  static method Mk<U>(a: U): G<U> => G<U>.A([a, a]);
  static method In<U>(a: U): H<U> => H<U>.A([a, a]);
  public static method Main(): int
    using var b := new Bx<)" + type + R"(>();
    var g := b.Mk()" + value + R"();
    Console.WriteLine((case g of A(x) => $"{x[0]},{x[1]}", N => "none"));
    var h := b.In()" + value + R"();
    Console.WriteLine((case h of A(x) => $"{x[0]},{x[1]}", N => "none"));
    var i := Mk<)" + type + ">(" + value + R"();
    Console.WriteLine((case i of A(x) => $"{x[0]},{x[1]}", N => "none"));
    var j := In<)" + type + ">(" + value + R"();
    Console.WriteLine((case j of A(x) => $"{x[0]},{x[1]}", N => "none"));
    return 0;
  end Main;
end Program;
)";
}

BEZEL_TEST(choice_literal_payload_11085, renamed_type_parameter_long_spec_35_3) {
    expectClean(genericBody("long", "5000000000L"),
                "5000000000,5000000000\n5000000000,5000000000\n"
                "5000000000,5000000000\n5000000000,5000000000\n");
}

// Base: SEGV.
BEZEL_TEST(choice_literal_payload_11085, renamed_type_parameter_string_spec_35_3) {
    expectClean(genericBody("string", "\"abc\""),
                "abc,abc\nabc,abc\nabc,abc\nabc,abc\n");
}

// The elements belong to the enclosing body, whose `T` is not the choice's:
// the choice is built at `In<T>` and at `T?`. Base: undefined payloads. Red too
// when the elements are lowered under the choice's substitution.
BEZEL_TEST(choice_literal_payload_11085, elements_keep_the_enclosing_type_parameter_spec_14_1) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public choice In<T>
  B(Y: T),
  Z;
end In;
public choice G<T>
  A(X: [2]T),
  N;
end G;
public choice R<T>
  A(owned X: Array<T>),
  N;
end R;
public class Program
  static method Nested<T>(a: T): G<In<T>> => G<In<T>>.A([In<T>.B(a), In<T>.Z]);
  static method Nullable<T>(a: T): R<T?> => R<T?>.A([a, null]);
  public static method Main(): int
    var g := Nested<int>(7);
    Console.WriteLine((case g of A(x) => (case x[0] of B(y) => $"{y}", Z => "z"), N => "none"));
    var r := Nullable<int>(7);
    Console.WriteLine((case r of A(x) => $"{x[0]},{x[1] = null}", N => "none"));
    return 0;
  end Main;
end Program;
)", "7\n7,True\n");
}

// §15.4 *Empty literals*: "The empty dictionary literal is also `[]`".
// Base: a null dictionary. Red too when `[]` makes no dictionary and the
// payload is refused.
BEZEL_TEST(choice_literal_payload_11085, empty_dictionary_payload_spec_15_4) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class W
end W;
public choice Q
  D(owned X: Dictionary<string, int>),
  O(owned X: OwningDictionary<string, W>),
  P(owned X: Dictionary<string, int>?);
end Q;
public class Program
  static method Mk(): Result<Dictionary<string, int>, string>
    return Ok([]);
  end Mk;
  public static method Main(): int
    var d := Q.D([]);
    Console.WriteLine((case d of Q.D(x) => x.Count, _ => -1));
    var o := Q.O([]);
    Console.WriteLine((case o of Q.O(x) => x.Count, _ => -1));
    var p := Q.P([]);
    Console.WriteLine((case p of Q.P(x) => x?.Count ?? -1, _ => -1));
    var r := Mk();
    Console.WriteLine((case r of Ok(x) => x.Count, Error(e) => -1));
    return 0;
  end Main;
end Program;
)", "0\n0\n0\n0\n");
}

// The choice is another module's. Base: SEGV.
BEZEL_TEST(choice_literal_payload_11085, imported_choice_payloads_spec_15_4) {
    const JitResult r = bezel::test::runAotModulesChecked(
        {{"L", R"(
module L;
import System;
import System.Collections.Generic;
public choice Q
  D(owned X: Dictionary<string, int>),
  H(owned X: Array<long>),
  N;
end Q;
)"},
         {"M", R"(
module M;
import System;
import System.Collections.Generic;
import L;
public class Program
  public static method Main(): int
    var d := Q.D([]);
    Console.WriteLine((case d of Q.D(x) => x.Count, _ => -1));
    var h := Q.H([7, 5000000000L]);
    Console.WriteLine((case h of Q.H(x) => $"{x[0]},{x[1]}", _ => "none"));
    return 0;
  end Main;
end Program;
)"}},
        "M");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n7,5000000000\n"));
}

// The builder is the one a `return` uses: there `[]` of a dictionary was null
// as well, and the first write to it a SEGV.
BEZEL_TEST(choice_literal_payload_11085, returned_empty_dictionary_spec_15_4) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Mk(): owned Dictionary<string, int>
    return [];
  end Mk;
  public static method Main(): int
    using var d := Mk();
    d["a"] := 1;
    Console.WriteLine(d.Count);
    return 0;
  end Main;
end Program;
)", "1\n");
}

// §15.4 gives a `case` arm no target type, so the literal has no value there.
// Base: compiles, and the program reads an undefined payload.
BEZEL_TEST(choice_literal_payload_11085, literal_in_a_case_arm_is_refused_spec_15_4) {
    const JitResult r = bezel::test::runAot(R"(
module M;
import System;
import System.Collections.Generic;
public choice Q
  Arr(Xs: [2]int),
  None;
end Q;
public class Program
  public static method Main(): int
    var k := 7;
    var b := Q.Arr((case k of 7 => [1, 2], _ => [3, 4]));
    Console.WriteLine((case b of Q.Arr(a) => a[0], Q.None => 0));
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":12:20: the argument for payload `Xs` of case `Arr` has no value"));
}

}  // namespace
