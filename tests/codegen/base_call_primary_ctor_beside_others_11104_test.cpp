// fix #11104, first half (§22.8, §22.10, §22.5, v0.377): a base-constructor
// call that selects the PRIMARY constructor of a base which declares others
// beside it. §22.8: "step 0" stores the primary parameters, step 1 calls the
// base of that base, and step 2 runs the field initializers. Codegen found no
// declared constructor for the call and did steps 1 and 2 not at all, so every
// field of the base stayed zero: the string field is null, and reading it ended
// the program with SIGSEGV. The inheritance clause had the same hole where it
// leaves out an argument that has a default.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

BEZEL_TEST(base_call_primary_ctor_beside_others_11104, base_call_spec_22_8) {
    const auto r = runAot(R"bzl(module M;
import System;
public class K(V: int, W: int := 4)
  public N: int := 5;
  public S: string := $"s{V}";
  public constructor(text: string) this(text.Length, 9); end constructor;
  public method Show(): string => $"{V} {W} {N} {S}";
end K;
public class D: K
  public constructor(z: int) base(z); end constructor;
end D;
public class Program
  public static method Main(): int
    using var d := new D(3);
    Console.WriteLine(d.Show());
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3 4 5 s3\n"));
}

BEZEL_TEST(base_call_primary_ctor_beside_others_11104, inheritance_clause_with_defaulted_tail_spec_22_10) {
    const auto r = runAot(R"bzl(module M;
import System;
public class K(V: int, W: int := 4)
  public N: int := 5;
  public S: string := $"s{V}";
  public constructor() this(8, 9); end constructor;
  public constructor(text: string) this(text.Length, 9); end constructor;
  public method Show(): string => $"{V} {W} {N} {S}";
end K;
public class D(z: int): K(z)
end D;
public class Program
  public static method Main(): int
    using var d := new D(3);
    Console.WriteLine(d.Show());
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3 4 5 s3\n"));
}

BEZEL_TEST(base_call_primary_ctor_beside_others_11104, named_arguments_run_in_textual_order_spec_22_5) {
    const auto r = runAot(R"bzl(module M;
import System;
public class Log
  public static method S(s: string): string Console.Write(s); return s; end S;
end Log;
public class K(a: string, b: string)
  public constructor(n: int) this("n", "m"); end constructor;
  public method R(): string => $" {a}{b}";
end K;
public class D: K
  public constructor() base(b := Log.S("1"), a := Log.S("2")); end constructor;
end D;
public class Program
  public static method Main(): int
    using var d := new D();
    Console.WriteLine(d.R());
    using var k := new K(b := Log.S("3"), a := Log.S("4"));
    Console.WriteLine(k.R());
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("12 21\n34 43\n"));
}

BEZEL_TEST(base_call_primary_ctor_beside_others_11104, captured_parameter_lives_on_in_the_body_spec_27_5) {
    const auto r = runAot(R"bzl(module M;
import System;
public class H
  public static method Ap(f: () -> int): int => f();
end H;
public class K(a: int, b: int := 4)
  public Z: string := $"z{a}";
  public constructor(t: string, u: string) this(1, 2); end constructor;
  public method R(): string => $"{a}{b}{Z}";
end K;
public class D: K
  public r: string := "";
  public constructor(s: string)
    base(H.Ap(lambda(): int => s.Length));
    s := s + "!";
    r := s;
  end constructor;
end D;
public class Program
  public static method Main(): int
    using var d := new D("abc");
    Console.WriteLine(d.R() + d.r);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("34z3abc!\n"));
}
