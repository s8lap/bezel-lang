// fix #10776 (defect 1) — an inline `[N](() -> T)` array whose literal
// elements are fresh function values keeps the reference it is given
// (§15.1, §28.9, v0.362).
//
// §28.9 (uniform +1 function-value slots): every function-value slot holds
// +1 and a +1 rvalue no slot adopts is a statement temp released at the end
// of its statement. An inline-array literal element IS a slot of the array
// that outlives the statement — the local-decl arm has adopted the temp since
// #9543 — but the return, field-initializer, record-construction, `with` and
// property-set arms stored the producer temp's RAW pointer and left the
// end-of-statement release to free the cell the array still named: a
// heap-use-after-free at every later read (`NewA(i)[0]()`, a copy, a by-value
// argument, a field read).
//
// WHAT THIS COMMIT DOES NOT DO (narrow #10776). The array has no release
// walker for its function-valued slots, so the reference the array now holds
// is not given back when the array dies: the UAF becomes a bounded LEAK, the
// same leak the local-decl arm (`var a: [2](() -> int) := [f, g]`) already
// has on the base. Giving the references back needs an element release walker
// (a new machinery counter), which is the #9543 migration's, so these rows
// assert NO MEMORY ERROR and the EXACT output, and deliberately not a leak
// count.
//
// ORACLE. `runAotChecked`; each program loops 200 times. MEASURED on the base
// (r30-c1 @ 9684a7004): every row is a heap-use-after-free.
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program printed the exact output (a heap-use-after-free aborts before
// the print), and neither AddressSanitizer nor the §28.9 over-release check
// fired. The exit code is NOT asserted: LeakSanitizer ends the process with a
// non-zero status for the bounded leak this commit leaves (see the header),
// and `r.ran` is false for that status.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

}  // namespace

// `NewA(i)` returns `[MkF(i), MkF(i + 1)]`; the caller reads it.
BEZEL_TEST(inline_array_fn_element_retain_10776, return_then_read_no_uaf_spec_15_1_28_9) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
class H
  public V: [2](() -> int) := Program.NewA(0);
end H;
public class Program
  static method MkF(i: int): () -> int
    var s := i.ToString() + "x";
    return lambda() => i + s.Length;
  end MkF;
  static method NewA(i: int): [2](() -> int) => [MkF(i), MkF(i+1)];
  static method UseA(x: [2](() -> int)): int => x[0]() + x[1]();
  static method Step(i: int): int
    var a := NewA(i);
    return UseA(a);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "41382\n");
}

// `var b := a;` copies the array; both are read.
BEZEL_TEST(inline_array_fn_element_retain_10776, local_copy_no_uaf_spec_15_1_28_9) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
class H
  public V: [2](() -> int) := Program.NewA(0);
end H;
public class Program
  static method MkF(i: int): () -> int
    var s := i.ToString() + "x";
    return lambda() => i + s.Length;
  end MkF;
  static method NewA(i: int): [2](() -> int) => [MkF(i), MkF(i+1)];
  static method UseA(x: [2](() -> int)): int => x[0]() + x[1]();
  static method Step(i: int): int
    var a := NewA(i);
    var b := a;
    return UseA(b) + UseA(a);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "82764\n");
}

// `UseA(NewA(i))`: the array is passed by value.
BEZEL_TEST(inline_array_fn_element_retain_10776, by_value_argument_no_uaf_spec_15_1_28_9) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
class H
  public V: [2](() -> int) := Program.NewA(0);
end H;
public class Program
  static method MkF(i: int): () -> int
    var s := i.ToString() + "x";
    return lambda() => i + s.Length;
  end MkF;
  static method NewA(i: int): [2](() -> int) => [MkF(i), MkF(i+1)];
  static method UseA(x: [2](() -> int)): int => x[0]() + x[1]();
  static method Step(i: int): int => UseA(NewA(i));
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "41382\n");
}

// `h.V := a` stores a returned array into a class field.
BEZEL_TEST(inline_array_fn_element_retain_10776, field_store_no_uaf_spec_15_1_28_9) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
class H
  public V: [2](() -> int) := Program.NewA(0);
end H;
public class Program
  static method MkF(i: int): () -> int
    var s := i.ToString() + "x";
    return lambda() => i + s.Length;
  end MkF;
  static method NewA(i: int): [2](() -> int) => [MkF(i), MkF(i+1)];
  static method UseA(x: [2](() -> int)): int => x[0]() + x[1]();
  static method Step(i: int): int
    var h := new H();
    var a := NewA(i);
    h.V := a;
    return UseA(h.V);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "41382\n");
}

// A class field initialised by a literal of two lambdas, read after construction.
BEZEL_TEST(inline_array_fn_element_retain_10776, field_initializer_no_uaf_spec_15_1_28_9) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
class H
  public V: [2](() -> int) := [lambda() => 1, lambda() => 2];
end H;
public class Program
  static method Step(i: int): int
    var h := new H();
    return h.V[0]() + h.V[1]();
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "600\n");
}

// `new RR([MkF(i), MkF(i + 1)])`: a record component.
BEZEL_TEST(inline_array_fn_element_retain_10776, record_positional_component_no_uaf_spec_15_1_28_9) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
record RR(V: [2](() -> int));
public class Program
  static method MkF(i: int): () -> int
    var s := i.ToString() + "x";
    return lambda() => i + s.Length;
  end MkF;
  static method Step(i: int): int
    var r := new RR([MkF(i), MkF(i + 1)]);
    return r.V[0]() + r.V[1]();
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "41382\n");
}

// `r with(V := [MkF(i), MkF(i + 1)])`.
BEZEL_TEST(inline_array_fn_element_retain_10776, record_with_replacement_no_uaf_spec_15_1_28_9) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
record RR(V: [2](() -> int), N: int);
public class Program
  static method MkF(i: int): () -> int
    var s := i.ToString() + "x";
    return lambda() => i + s.Length;
  end MkF;
  static method Step(i: int): int
    var r := new RR([MkF(0), MkF(1)], 3);
    var q := r with(V := [MkF(i), MkF(i + 1)]);
    return q.V[0]() + q.V[1]() + q.N;
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "41982\n");
}

// `h.V := [MkF(i), MkF(i + 1)]` through a property setter.
BEZEL_TEST(inline_array_fn_element_retain_10776, property_set_no_uaf_spec_15_1_28_9) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
class HP
  private _v: [2](() -> int) := [lambda() => 1, lambda() => 2];
  public property V: [2](() -> int)
    get => _v;
    set => _v := value;
  end V;
end HP;
public class Program
  static method MkF(i: int): () -> int
    var s := i.ToString() + "x";
    return lambda() => i + s.Length;
  end MkF;
  static method Step(i: int): int
    var h := new HP();
    h.V := [MkF(i), MkF(i + 1)];
    return h.V[0]() + h.V[1]();
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "41382\n");
}
