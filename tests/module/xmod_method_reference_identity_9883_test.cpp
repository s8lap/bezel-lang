// fix #9883 / #10165 / #10166 / #10167 (§27.7.1, v0.361) — a method or
// property reference formed in an IMPORTING module compares UNEQUAL (and
// hashes apart) to the same reference formed in the DECLARING module.
//
// §27.7.1 (v0.361), *Equality of function values*: "A method reference equals
// another method reference iff both denote the same method and, for instance
// references, are bound to the same receiver — receiver sameness being
// reference identity for class-typed receivers"; "A reference that captures no
// receiver — a static method reference to `M`, or the extension-method
// reference to `M` that §27.6 forms type-qualified, the receiver being the
// function's first parameter — equals every other such reference to `M`";
// "property references follow the method-reference rule (the getter is the
// method)"; and the function value's `GetHashCode` "agrees with this
// equality".
//
// ── THE DEFECT (MEASURED on r30-c1, the issues' `bezelc -c` + `--import`) ──
//
// The closure cell's fn word is the THUNK that forwards to the method (or, for
// a type-qualified property reference, the module's canonical getter lambda),
// and a thunk is per LLVM MODULE. The runtime's FN_ONLY / FN_PLUS_RECV rules
// (bz_closure_same / bz_closure_value_hash, bezel_runtime_events.cpp) compared
// that fn pointer, so every row below printed 0.
//
// The fix makes the fn word itself agree across modules: a plain method
// reference thunk is emitted LinkOnceODR as `bz$mref$<method key>`, a property
// reference thunk as `bz$pref$<Type.Prop>`, and a type-qualified getter cell
// stores a LinkOnceODR forwarder `bz$qref$<key>`; every module that forms the
// reference defines the same symbol and the linker folds them to one address.
//
// Each row prints `200200`: 200 equalities (+1) and 200 hash agreements
// (+1000). Every row is RED on the base (prints 0).

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

JitResult run(const char* lib, const char* entry) {
    std::vector<ModuleSource> mods;
    mods.push_back({"L", lib});
    mods.push_back({"M", entry});
    return runAotModules(std::move(mods), "M");
}

void expectPrints(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// #9883: a STATIC method reference (the issue's repro).
BEZEL_TEST(xmod_method_reference_identity_9883,
           imported_static_method_reference_equals_and_hashes_alike_27_7_1) {
    const char* lib = R"BZL(module L;
public class Util
  public static method F(x: int): int
    return x + 1;
  end F;
  public static method FRef(): (int) -> int
    return Util.F;
  end FRef;
end Util;
)BZL";
    const char* main = R"BZL(module M;
import L;
class C
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var e := Util.FRef();
      var f: (int) -> int := Util.F;
      if e = f then t += 1; end if;
      if e.GetHashCode() = f.GetHashCode() then t += 1000; end if;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL";
    expectPrints(run(lib, main), "200200\n");
}

// #10165: an INSTANCE method reference over an imported class-typed receiver,
// the SAME receiver object on both sides (the issue's repro, plus the hash).
//
// fix #10510 (§27.6, §28.3.8, v0.361): the reference over the receiver is
// formed INSIDE the declaring module and COMPARED there — the importing
// module's own reference over the same receiver is passed in as a plain
// function-typed parameter (§28.14's call-bounded tier) — because a method
// reference that is RETURNED over a plain parameter is a capture-bearing
// function value that outlives its source (the call), and §28.3.8's sink rule
// rejects it, exactly as it rejects the lambda twin
// `return lambda() => b.Get();` ("returned closure captures `b`, a plain
// (borrowing) parameter"). The property under test is unchanged: the
// reference formed in the DECLARING module and the one formed in the
// IMPORTING module, over the SAME receiver, compare equal and hash alike.
BEZEL_TEST(xmod_method_reference_identity_9883,
           imported_instance_method_reference_same_receiver_equal_10165) {
    const char* lib = R"BZL(module L;
public class Box
  public V: int := 0;
  public constructor(v: int) V := v; end constructor;
  public method Get(): int
    return V;
  end Get;
  public static method SameRef(b: Box, other: () -> int): bool
    var mine: () -> int := b.Get;
    return mine = other;
  end SameRef;
  public static method RefHash(b: Box): int
    var mine: () -> int := b.Get;
    return mine.GetHashCode();
  end RefHash;
end Box;
)BZL";
    const char* main = R"BZL(module M;
import L;
class C
  public static method Main(): int
    var t := 0;
    using var b := new Box(7);
    for var i in 0 ..< 200 do
      var f: () -> int := b.Get;
      if Box.SameRef(b, f) then t += 1; end if;
      if Box.RefHash(b) = f.GetHashCode() then t += 1000; end if;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL";
    expectPrints(run(lib, main), "200200\n");
}

// #10166: the type-qualified (unbound) EXTENSION method reference (the
// issue's repro, plus the hash).
BEZEL_TEST(xmod_method_reference_identity_9883,
           imported_unbound_extension_method_reference_equal_10166) {
    const char* lib = R"BZL(module L;
public class K
  public constructor() end constructor;
end K;
public extension K
  public method Inc(a: int): int
    return a + 1;
  end Inc;
end;
public class Util
  public static method IncRef(): (K, int) -> int
    return K.Inc;
  end IncRef;
end Util;
)BZL";
    const char* main = R"BZL(module M;
import L;
class C
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var e := Util.IncRef();
      var f: (K, int) -> int := K.Inc;
      if e = f then t += 1; end if;
      if e.GetHashCode() = f.GetHashCode() then t += 1000; end if;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL";
    expectPrints(run(lib, main), "200200\n");
}

// #10167: the type-qualified PROPERTY reference `Box.Size` (the issue's
// repro, plus the hash).
BEZEL_TEST(xmod_method_reference_identity_9883,
           imported_type_qualified_property_reference_equal_10167) {
    const char* lib = R"BZL(module L;
public class Box
  public V: int := 0;
  public constructor(v: int) V := v; end constructor;
  public property Size: int => V;
  public static method SizeRef(): (Box) -> int
    return Box.Size;
  end SizeRef;
end Box;
)BZL";
    const char* main = R"BZL(module M;
import L;
class C
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var e := Box.SizeRef();
      var f: (Box) -> int := Box.Size;
      if e = f then t += 1; end if;
      if e.GetHashCode() = f.GetHashCode() then t += 1000; end if;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL";
    expectPrints(run(lib, main), "200200\n");
}

// #10167's bound sibling: a property reference over the SAME imported
// class-typed receiver (`b.Size`) — "property references follow the
// method-reference rule", so it is #10165's rule for a getter.
BEZEL_TEST(xmod_method_reference_identity_9883,
           imported_bound_property_reference_same_receiver_equal_10167) {
    const char* lib = R"BZL(module L;
public class Box
  public V: int := 0;
  public constructor(v: int) V := v; end constructor;
  public property Size: int => V;
  public static method SizeRef(b: Box): () -> int
    return b.Size;
  end SizeRef;
end Box;
)BZL";
    const char* main = R"BZL(module M;
import L;
class C
  public static method Main(): int
    var t := 0;
    using var b := new Box(7);
    for var i in 0 ..< 200 do
      var e := Box.SizeRef(b);
      var f: () -> int := b.Size;
      if e = f then t += 1; end if;
      if e.GetHashCode() = f.GetHashCode() then t += 1000; end if;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL";
    expectPrints(run(lib, main), "200200\n");
}
