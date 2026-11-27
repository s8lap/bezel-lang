// Codegen — issue #9606: a `string` `ref` (or `out`) formal written through an
// ACCESSOR target (`Bump(ref xs[0], "c")`) leaked the string the copy-out
// produced — and, when the callee threw after storing, freed the element's own
// reference (a heap-use-after-free).
//
// THE RULE.
//   §22.3 (v0.360), *`ref` local and field targets alias; accessor targets
//   bracket*: an indexer slot or property target is "copy-in / copy-out ...:
//   for `ref`, the getter is called once to produce the callee's slot value
//   (for `out` no getter call occurs); on **normal return** the setter is
//   called once with the slot's final value", and "on an exception exit no
//   write-back occurs".
//   §28.9 (v0.360), *Runtime-managed types*: `string` is runtime-managed, so
//   every reference to one is given back exactly once.
//
// THE DEFECT. The callee's `s := s + t` through a `string` `ref` formal is
// `lowerStringRefParamStore` (#2321): load-old, store-new, RELEASE-OLD — it
// treats the aliased slot as owning the value it holds. The caller's copy-in
// slot held only a BORROW of the element's value, so the callee released the
// element's reference to the displaced value, and the setter's own
// retain-new / release-displaced then counted the produced string twice: one
// string lost per bracket (or, on the exception edge, no write-back at all and
// the element left naming a freed string).
//
// THE FIX (LlvmBackend_Assign.cpp, `emitAccessorRefArgCopyIn` /
// `emitAccessorRefArgWriteBacks`; the three call sites that know the formal's
// declared type). For a `string` formal the copy-in slot OWNS what it holds:
// the copy-in retains the copied value (unless the getter's own value is
// already a fresh `+1`), the write-back releases the slot's reference after
// the setter has taken the element's own, and the exception edge gives it back
// through a scope entry. The `closure` twin is #9457.
//
// ORACLE: `runAotChecked` (generated-code ASan + LSan) and the program's own
// stdout. Each row's program is the issue's shape in one more accessor kind.
// The base-green twins (a plain local target, a callee that does not write, an
// `Array<int>` element, a field of an element, a `string?` slot, an imported
// callee, a self-assignment) are corpus candidates, not rows here.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory
// error or leak fired; a marker otherwise.
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

const char* kRow1 = R"BZL(
module M;
import System;
public class Program
  public static method Bump(ref s: string, t: string) s := s + t; end Bump;
  public static method Main(): int
    var xs: Array<string> := ["a", "b"];
    for var i in 0 ..< 200 do
      Bump(ref xs[0], "c");
    end for;
    Console.WriteLine(xs[0].Length);
    return 0;
  end Main;
end Program;
)BZL";

const char* kRow2 = R"BZL(
module M;
import System;
public class Program
  public static method Bump(ref s: string, t: string) s := s + t; end Bump;
  public static method Main(): int
    var d := new Dictionary<string, string>();
    d["k"] := "v";
    for var i in 0 ..< 200 do
      Bump(ref d["k"], "c");
    end for;
    Console.WriteLine(d["k"].Length);
    return 0;
  end Main;
end Program;
)BZL";

const char* kRow3 = R"BZL(
module M;
import System;
public class Box
  private f: string;
  public constructor() this.f := "a"; end constructor;
  public property P: string
    get => this.f;
    set => this.f := value;
  end P;
end Box;
public class Program
  public static method Bump(ref s: string, t: string) s := s + t; end Bump;
  public static method Main(): int
    using var b := new Box();
    for var i in 0 ..< 200 do
      Bump(ref b.P, "c");
    end for;
    Console.WriteLine(b.P.Length);
    return 0;
  end Main;
end Program;
)BZL";

const char* kRow4 = R"BZL(
module M;
import System;
public class Program
  public static method Make(out s: string, t: string) s := t + "!"; end Make;
  public static method Main(): int
    var xs: Array<string> := ["a" + "b"];
    for var i in 0 ..< 200 do
      Make(out xs[0], "c" + "d");
    end for;
    Console.WriteLine(xs[0]);
    return 0;
  end Main;
end Program;
)BZL";

const char* kRow5 = R"BZL(
module M;
import System;
public class Program
  public static method Bump(ref s: string, t: string, boom: bool)
    s := s + t;
    if boom then throw new Exception("x"); end if;
  end Bump;
  public static method Swallow() end Swallow;
  public static method Main(): int
    var xs: Array<string> := ["a" + "b"];
    var caught := 0;
    for var i in 0 ..< 200 do
      try
        Bump(ref xs[0], "c", (i / 2) * 2 = i);
      catch
        Exception => Swallow(),
      end try;
    end for;
    Console.WriteLine(caught);
    Console.WriteLine(xs[0].Length);
    return 0;
  end Main;
end Program;
)BZL";

const char* kRow6 = R"BZL(
module M;
import System;
public class Program
  public static method Bump(ref s: string, t: string) s := s + t; end Bump;
  public static method Fwd(ref s: string) Bump(ref s, "q"); Bump(ref s, "r"); end Fwd;
  public static method Main(): int
    var xs: Array<string> := ["a" + "b"];
    for var i in 0 ..< 200 do
      Fwd(ref xs[0]);
    end for;
    Console.WriteLine(xs[0].Length);
    return 0;
  end Main;
end Program;
)BZL";

const char* kRow7 = R"BZL(
module M;
import System;
public class Holder
  public n: int;
  public constructor(ref s: string, t: string) s := s + t; this.n := s.Length; end constructor;
end Holder;
public class Program
  public static method Main(): int
    var xs: Array<string> := ["a" + "b"];
    var total := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder(ref xs[0], "c");
      total := total + h.n;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)BZL";

}  // namespace

// Row 1. The issue's own program (its `WriteLine` prints the Length so the result is a value, not 200 chars): RED on r30-c1 (one string leaked, exit 1).
BEZEL_TEST(codegen_ref_string_accessor_bracket_9606,
           issue_repro_array_element_string_ref_formal_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kRow1), "201\n");
}

// Row 2. A `Dictionary<string,string>` value slot is an accessor target too (stdlib §4.8): RED on r30-c1 (leak).
BEZEL_TEST(codegen_ref_string_accessor_bracket_9606,
           dictionary_value_string_ref_formal_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kRow2), "201\n");
}

// Row 3. A block-form property with a field-reading getter: RED on r30-c1 (leak).
BEZEL_TEST(codegen_ref_string_accessor_bracket_9606,
           property_setter_string_ref_formal_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kRow3), "201\n");
}

// Row 4. The `out` spelling: no getter, the callee's `+1` string is the slot's own. RED on r30-c1 (200 strings leaked).
BEZEL_TEST(codegen_ref_string_accessor_bracket_9606,
           out_string_array_element_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kRow4), "cd!\n");
}

// Row 5. A callee that stores and THEN throws on every other call: §22.3 "on an exception exit no write-back occurs", so the element keeps its value and the slot's reference is given back by the unwind. RED on r30-c1 (heap-use-after-free: the callee released the element's reference).
BEZEL_TEST(codegen_ref_string_accessor_bracket_9606,
           throwing_callee_releases_the_slot_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kRow5), "0\n102\n");
}

// Row 6. A `ref` formal forwarded to another `ref string` callee: one bracket at the caller, two stores below it.
BEZEL_TEST(codegen_ref_string_accessor_bracket_9606,
           forwarded_string_ref_formal_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kRow6), "402\n");
}

// Row 7. A constructor's `ref` string formal (the bracket is built by the same argument code).
BEZEL_TEST(codegen_ref_string_accessor_bracket_9606,
           constructor_string_ref_formal_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kRow7), "20500\n");
}
