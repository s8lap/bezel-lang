// Regression test for issue #10815 — the INTERFACE (itable) dispatch of a
// §11.2-widened implementation read its argument from the WRONG BYTES, so
// the implementation saw a garbage value (or a `NullReferenceException` from
// the garbage pointer) instead of the caller's.
//
// THE RULE (§11.2 rule 1, v0.363): "An implementation may declare a
// parameter as `T?` where the interface requires `T` (the implementation
// accepts more inputs than the interface promises to pass)." The
// implementation is the member the dispatch runs, so it must receive the
// argument's VALUE (§12: dispatch runs the most-derived implementation).
//
// THE DEFECT. An itable slot's ABI is the INTERFACE's obligation ABI — the
// ABI the dispatch site types its call against (`ensureNullableWideningThunk`'s
// own contract: "The thunk has the interface's ABI and wraps each widened
// argument (T -> {i8 1, T}) before forwarding to the impl body"). The SHARED
// itable honours that: its slot holds the §11.2 widening thunk.
//
// A per-CLASS-instantiation itable (`specializedVtableFor`'s block (b), and
// the #10501 per-INTERFACE-instantiation itable beside it) installs a
// SPECIALIZED implementation body in the slot — the erased template body has
// the wrong layout for the instantiation, which is why the specialized body is
// built at all. That body's own ABI is the IMPLEMENTATION's: for a widened
// parameter it is the tagged `{i8 hasValue, T}` carrier, NOT the interface's.
// Installing it verbatim left the specialized slot's ABI different from the
// shared slot's (and from the call site's), so the dispatch passed the NARROW
// argument where the callee read the WIDE carrier: the implementation read
// `hasValue` from the argument's low byte and its payload from the adjacent
// bytes.
//
// MEASURED on the base (r30-c1 @ c2afce3da), the issue's own repro
// (`/var/tmp/bezel-scratch/r47-m117-10788/probes/p7_iface.bzl`): the program
// raised `System.NullReferenceException` (exit 70) — the garbage payload was
// read as a pointer. The reviewer's `m14_iface` probe printed the garbage
// value `e2484192` for every interface call while the CLASS-VTABLE half of the
// same family was already correct (`b0,e5,g10,b15,e20,g25,` — #10788).
//
// ORACLE: `runAot` for the value rows, `runAotChecked` (generated-code
// ASan + LSan) for the 200-iteration row; exact stdout and exit code.
//
// fix #10934 (§11.2, v0.377): the classes that implement the interface and
// have NO base class do NOT mark the implementing member `override` any more.
// §11.2 (v0.377): "On a class, a member that implements an interface member
// is marked `override` only where it also overrides a virtual member of a
// base class. An interface is not a base class, so the marker on a member
// that only implements is an `override` that matches no virtual member, a
// compile error (§12.1)." The first row's classes DO have a base class
// (`VB<int>`, whose `M` is `virtual`), so they keep the marker; the four rows
// below it do not, so their members lost it. What each row pins (the widened
// argument's value) is unchanged.
//
// per §11.2, §12, §12.1, §14.1, §28.9 (issue #10815)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's repro: a generic interface `I<T>`, a generic class `E<U>` that
// implements `I<int>` with a WIDENED parameter (`M(x: int?)` where the
// interface declares `M(x: T)` at `T = int`), and the class-vtable half of the
// same family (`VB<T>`) so the two halves of #10788's family are pinned
// together. Each iteration appends the class-vtable dispatch's value and then
// the interface dispatch's value, so the two halves interleave.
//
// Base (r30-c1 @ c2afce3da): `Unhandled exception: System.NullReferenceException`
// (exit 70) — the garbage payload was read as a pointer.
BEZEL_TEST(itable_slot_argument_values_10815,
           widened_interface_implementation_reads_the_callers_value_spec_11_2) {
    expectClean(runAot(R"(
module M;
public interface I<T>
  method M(x: T): string;
end I;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "b" + x.ToString();
end VB;
public class E<U>: VB<int>, I<int>
  public constructor() end constructor;
  public override method M(x: int?): string
    if x = null then return "enull"; end if;
    return "e" + x!.ToString();
  end M;
end E;
public class G<U>: VB<int>, I<int>
  public constructor() end constructor;
  public override method M(x: int): string => "g" + x.ToString();
end G;
public class Program
  public static method Main(): int
    var s := "";
    var i := 0;
    while i < 6 do
      var b: VB<int> := new VB<int>();
      if i mod 3 = 1 then b := new E<string>(); end if;
      if i mod 3 = 2 then b := new G<bool>(); end if;
      s := s + b.M(i * 5) + ",";
      var q: I<int> := new E<string>();
      s := s + q.M(i * 5) + ";";
      i := i + 1;
    end while;
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
)"), "b0,e0;e5,e5;g10,e10;b15,e15;e20,e20;g25,e25;\n");
}

// The same defect, with a NON-GENERIC interface: the widening is then the
// interface's own declaration (`M(x: int)`) against the implementation's
// `M(x: int?)` — no type parameter is involved, so nothing of the erasure
// machinery (§14.1) is in the way.
//
// Base: `e1` — the implementation read the carrier's payload from the bytes
// next to the argument (the caller's value was 7).
BEZEL_TEST(itable_slot_argument_values_10815,
           non_generic_interface_widened_implementation_reads_the_callers_value_spec_11_2) {
    expectClean(runAot(R"(
module M;
public interface I
  method M(x: int): string;
end I;
public class E<U>: I
  public constructor() end constructor;
  public method M(x: int?): string
    if x = null then return "enull"; end if;
    return "e" + x!.ToString();
  end M;
end E;
public class Program
  public static method Main(): int
    var q: I := new E<string>();
    Console.WriteLine(q.M(7));
    return 0;
  end Main;
end Program;
)"), "e7\n");
}

// A RECORD argument: the widened carrier holds the record's own struct, so
// the value crosses as a struct, not as an integer.
//
// Base: `e1` — the implementation read the record's fields from the wrong
// bytes (the caller's record held `V = 7`).
BEZEL_TEST(itable_slot_argument_values_10815,
           record_param_widened_implementation_reads_the_callers_value_spec_11_2) {
    expectClean(runAot(R"(
module M;
public record R
  public V: int;
  public constructor(v: int) V := v; end constructor;
end R;
public interface I
  method M(x: R): string;
end I;
public class E<U>: I
  public constructor() end constructor;
  public method M(x: R?): string => "e" + x!.V.ToString();
end E;
public class Program
  public static method Main(): int
    var q: I := new E<string>();
    Console.WriteLine(q.M(new R(7)));
    return 0;
  end Main;
end Program;
)"), "e7\n");
}

// TWO widened parameters in one method: the bridge must box every widened
// position, not only the first.
//
// Base: `enull` — the implementation read the first argument's `hasValue`
// from the wrong byte and took the null branch.
BEZEL_TEST(itable_slot_argument_values_10815,
           two_widened_params_read_the_callers_values_spec_11_2) {
    expectClean(runAot(R"(
module M;
public interface I<T>
  method M(x: T, y: T): string;
end I;
public class E<U>: I<int>
  public constructor() end constructor;
  public method M(x: int?, y: int?): string
    if x = null or y = null then return "enull"; end if;
    return "e" + x!.ToString() + "/" + y!.ToString();
  end M;
end E;
public class Program
  public static method Main(): int
    var q: I<int> := new E<string>();
    Console.WriteLine(q.M(3, 4));
    return 0;
  end Main;
end Program;
)"), "e3/4\n");
}

// The dispatch made from INSIDE a generic method: the call site's own
// substitution is active there, so the argument's representation is the
// substituted one.
//
// Base: `e2472784` — the implementation read the payload from the bytes next
// to the argument (the caller's value was 9).
BEZEL_TEST(itable_slot_argument_values_10815,
           call_inside_a_generic_method_reads_the_callers_value_spec_11_2) {
    expectClean(runAot(R"(
module M;
public interface I<T>
  method M(x: T): string;
end I;
public class E<U>: I<int>
  public constructor() end constructor;
  public method M(x: int?): string
    if x = null then return "enull"; end if;
    return "e" + x!.ToString();
  end M;
end E;
public class Use<T>
  public constructor() end constructor;
  public method Go(q: I<int>): string => q.M(9);
end Use;
public class Program
  public static method Main(): int
    var u := new Use<string>();
    Console.WriteLine(u.Go(new E<bool>()));
    return 0;
  end Main;
end Program;
)"), "e9\n");
}

// 200 iterations under the checked oracle (generated-code ASan + LSan): the
// implementation must see the caller's value on EVERY iteration. The base
// matched none of them (the garbage payload never equals the caller's value).
BEZEL_TEST(itable_slot_argument_values_10815,
           widened_interface_implementation_value_survives_200_iterations_spec_11_2_28_9) {
    JitResult r = runAotChecked(R"(
module M;
public interface I<T>
  method M(x: T): string;
end I;
public class E<U>: I<int>
  public constructor() end constructor;
  public method M(x: int?): string
    if x = null then return "null"; end if;
    return x!.ToString();
  end M;
end E;
public class Program
  public static method Main(): int
    var ok := 0;
    var q: I<int> := new E<string>();
    var i := 0;
    while i < 200 do
      if q.M(i * 5) = (i * 5).ToString() then ok := ok + 1; end if;
      i := i + 1;
    end while;
    Console.WriteLine(ok.ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}
