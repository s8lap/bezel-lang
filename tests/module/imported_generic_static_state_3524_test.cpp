// fix #3524 (§14.1 Generic declarations, §22.7 Constructors, §22.12 Static
// members, §2.8.3 Transitive closure and type identity rule 4, v0.376): the
// static state of an IMPORTED generic class. Its static constructor and the
// initializers of its static fields do not cross the module boundary, so
// the importer cannot give an instantiation a constructor of its own the way
// it does for a class it declares. Each construction keeps the route it
// had: the implicit base call runs the defining module's constructor, a
// `new` compiles the body that crossed.
//
// The first two rows are CONTROLS: green on r30-c1, and red under the fix that chose
// the route by the type argument instead (a055f45dd, the third design of
// #3524 as first handed back): row 1 printed 0, row 2 printed `0 1`.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::ModuleSource;

namespace {

void expectOutput(const std::string& lib, const std::string& app,
                  const std::string& out) {
    auto r = bezel::test::runAotModules(
        {ModuleSource{"Lib", lib}, ModuleSource{"App", app}}, "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// §22.7: "A static constructor runs once before the type's first use", and a
// run of an instance constructor is a use, "the base's too, when a derived
// class's construction chains to it".
BEZEL_TEST(module_imported_generic_static_state_3524,
           control_static_constructor_runs_before_the_implicit_base_call) {
    expectOutput(R"(module Lib;
public class G<T>
  public static c: int := 0;
  public m: int;
  static constructor() c := 9; end constructor;
  public constructor() m := c; end constructor;
end G;
)",
                 R"(module App;
import Lib;
public class D: G<long>
  public z: int := 1;
end D;
class C
  public static method Main(): int
    using var a := new D();
    Console.WriteLine($"{a.m} {a.z}");
    return 0;
  end Main;
end C;
)",
                 "9 1\n");
}

// §22.12: "Each distinct instantiation has its own static state", one copy
// of it (§2.8.3 rule 4): what the constructor of `G<int>` counts in `c` and
// reads from `limit` is what the program reads and writes as `G<int>.c`
// and `G<int>.limit`.
BEZEL_TEST(module_imported_generic_static_state_3524,
           control_constructor_and_program_use_one_static_cell) {
    expectOutput(R"(module Lib;
public class G<T>
  public static c: int := 0;
  public static limit: int := 1;
  public m: int;
  public constructor() c := c + 1; m := limit; end constructor;
end G;
)",
                 R"(module App;
import Lib;
class C
  public static method Main(): int
    G<int>.limit := 5;
    using var a := new G<int>();
    using var b := new G<int>();
    Console.WriteLine($"{G<int>.c} {b.m}");
    return 0;
  end Main;
end C;
)",
                 "2 5\n");
}

// §22.7, §22.12, §2.8.3 rule 4: the static state of `G<long>` is one, and
// its static constructor runs before its first use, whichever module names
// the instantiation. The library builds `LD: G<long>` and `G<long>`; the
// application reads `G<long>.k`. MEASURED on r49-batch27p: `9 0 3` (`new
// G<long>()` in the library never ran the static constructor); a7bfb00f1,
// the fourth design as first handed back: `0 0 3` — both modules emitted
// the instantiation's initialization under one weak name, the
// application's without the static constructor, and the linker kept one.
BEZEL_TEST(module_imported_generic_static_state_3524,
           library_instantiation_keeps_its_static_constructor) {
    expectOutput(R"(module Lib;
public class G<T>
  public static c: int := 0;
  public static k: int := 3;
  public m: int;
  static constructor() c := 9; end constructor;
  public constructor() m := c; end constructor;
end G;
public class LD: G<long>
  public z: int := 1;
end LD;
public class H
  public static method Mk(): int
    using var a := new LD();
    return a.m;
  end Mk;
  public static method Mk2(): int
    using var a := new G<long>();
    return a.m;
  end Mk2;
end H;
)",
                 R"(module App;
import Lib;
class C
  public static method Main(): int
    Console.WriteLine($"{H.Mk()} {H.Mk2()} {G<long>.k}");
    return 0;
  end Main;
end C;
)",
                 "9 9 3\n");
}

// F5-E of the fifth review. §22.12: one instantiation has one static state.
// `D: Mi<long>` is a class of the application over `Mi<U>: G<U>` of the
// library. The constructor that builds `G`'s part of a `D` is the one the
// library compiled (§2.5), so every member of `G` that runs for a `D` has to
// be that module's too: a bare name, an inherited call, a default argument,
// `D.c`, a reference and a virtual call read the cell that constructor
// counts in. MEASURED on r30-c1 6d7a65df5: `201 0 0 201 0 201 201 0`; the
// fifth design as handed back: eight zeros.
BEZEL_TEST(module_imported_generic_static_state_3524,
           class_of_the_importer_over_a_library_middle_class) {
    expectOutput(R"(module Lib;
import System;
import System.Collections.Generic;
public class G<T>
  public static c: int := 0;
  public constructor() c := c + 1; end constructor;
  public virtual method V(): int => c;
  public method M(): int => c;
  public static method S(): int => c;
  public override method ToString(): string => $"{c}";
  public method Df(k: int := c): int => k;
end G;
public class Mi<U>: G<U> public z: int := 1; end Mi;
)",
                 R"(module App;
import Lib;
import System;
import System.Collections.Generic;
public class D: Mi<long>
  public method I(): int => c;
  public method Bs(): int => M();
  public static method DS(): int => S();
  public method R(): int => Df();
end D;
public class Program
  public static method Main(): int
    for var turn in 0..<200 do using var d := new D(); end for;
    using var q := new D();
    var f: () -> int := q.V;
    Console.WriteLine($"{q.I()} {q.Bs()} {D.DS()} {q.R()} {D.c} {f()} {q.V()} {q.M()}");
    return 0;
  end Main;
end Program;
)",
                 "201 201 201 201 201 201 201 201\n");
}

// F5-F. `LD: G<long>` is a class of the library, built by the library's
// constructor of `G<long>` (§14.1). The application reads through it: a
// default argument, references to a static and an instance method, the
// `Object` slot of a class below it, a bare name, and the qualified name.
// MEASURED on r30-c1 6d7a65df5: `201 201 201 201 201 201 0 0`; the fifth
// design as handed back: `0 0 0 0 201 201 201 201`.
BEZEL_TEST(module_imported_generic_static_state_3524,
           library_class_read_from_the_importer) {
    expectOutput(R"(module Lib;
import System;
import System.Collections.Generic;
public class G<T>
  public static c: int := 0;
  public constructor() c := c + 1; end constructor;
  public virtual method V(): int => c;
  public method M(): int => c;
  public static method S(): int => c;
  public override method ToString(): string => $"{c}";
  public method Df(k: int := c): int => k;
end G;
public class LD: G<long> public z: int := 1; end LD;
)",
                 R"(module App;
import Lib;
import System;
import System.Collections.Generic;
public class D: LD
  public method I(): int => c;
  public method R(): int => Df();
end D;
public class Program
  public static method Main(): int
    for var turn in 0..<200 do using var d := new D(); end for;
    using var q := new D();
    var f: () -> int := D.S;
    var m: () -> int := q.M;
    Console.WriteLine($"{q.Df()} {f()} {m()} {q.ToString()} {q.I()} {q.R()} {q.M()} {G<long>.c}");
    return 0;
  end Main;
end Program;
)",
                 "201 201 201 201 201 201 201 201\n");
}

// §22.12, §2.8.3 rule 4: `Mk.Go<U>` names a class that the library does not
// export, so its body does not cross and runs as the library compiled it. The
// two `D` objects made before the call, the one the call makes and the one
// after it are four of `G<int>`. MEASURED on r30-c1 b39da9ef0: `4 0 0 0`; with
// the application building `G<int>` in spite of that body: `2 3 3 3`.
BEZEL_TEST(module_imported_generic_static_state_3524,
           library_body_that_does_not_cross_counts_in_the_same_cell) {
    expectOutput(R"(module Lib;
public class G<T>
  public static c: int := 0;
  public constructor() c := c + 1; end constructor;
  public virtual method V(): int => c;
  public static method S(): int => c;
end G;
class Hid public static n: int := 1; end Hid;
public class Mk
  public static method Go<U>(): int
    using var g := new G<U>();
    return Hid.n + G<U>.S();
  end Go;
end Mk;
)",
                 R"(module App;
import Lib;
public class D: G<int> public z: int := 1; end D;
public class Program
  public static method Main(): int
    do using var a := new D(); using var b := new D(); end;
    Console.Write($"{Mk.Go<int>()} ");
    using var q := new D();
    Console.WriteLine($"{D.c} {q.V()} {D.S()}");
    return 0;
  end Main;
end Program;
)",
                 "4 4 4 4\n");
}
