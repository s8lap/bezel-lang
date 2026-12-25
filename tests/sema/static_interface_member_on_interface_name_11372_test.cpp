// Regression test for issue #11372 (sema, §11.8, v0.376).
//
// Spec §11.8 (v0.376): "calling a static member on the interface name
// (`INumber<int>.Zero()`) is a compile error — the interface declares no
// bodies to run". A static interface member is a CONTRACT the conforming
// type satisfies (§11.8: "A conforming type declares `class Meters:
// INumber<Meters>` and supplies the static members with exact signatures");
// the interface itself has no body behind that name, so the call has nothing
// to run.
//
// MEASURED on the base (r30-c1, `642d5faac`): `IP.Make()` over an interface
// with `static method Make(): owned Widget;` COMPILED — with only the codegen
// track's own "internal: lowerLocalDecl's initializer expression failed to
// lower to a value for this local's slot (degraded to a zero-initialized
// value)" note — and the program then died with SIGSEGV (exit 139) on the
// first field read (the local held a null pointer). The `int`-returning twin
// (`IP.Zero()`) compiled with the same note, printed the degraded `0` and
// exited 0 — a silently wrong program. The method-group spelling
// (`var f := IP.Make;`) compiled with the same note, printed `ok` and exited
// 0. A compiler that accepts a program with no body to run and then hands the
// program a null pointer (or a degraded zero) is the defect; the §11.8
// refusal replaces all three.
//
// The refusal is at the MEMBER ACCESS, so the CALL and the READ (the method
// group, §27.6) are covered by one report.
//
// The two rows that are green on the base are the suite's BOUNDARY CONTROLS:
// they are the shapes a plausible wrong fix breaks — a fix that refuses every
// static member reached through a type name (`conforming class`), and a fix
// that refuses a static member whose DECLARING type is an interface without
// asking whether the receiver is a type name (`type parameter`).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// The interface's own name reaches the interface's static member.
constexpr const char* kRefusal =
    "cannot call the static member `Make` on the interface `IP`";

}  // namespace

// The issue's repro: a static interface member called through the interface's
// own name.
BEZEL_TEST(sema_static_interface_member_on_interface_name_11372,
           interface_name_static_call_is_rejected_spec_11_8) {
    auto r = runAot(R"bzl(module M;
public interface IP
  static method Make(): owned Widget;
end IP;
public class Widget
  public Value: int;
  public constructor() Value := 7; end constructor;
end Widget;
public class Program
  public static method Main(): int
    var w := IP.Make();
    Console.WriteLine(w.Value);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRefusal));
}

// The `int`-returning twin: on the base this compiled, printed NOTHING and
// exited 0 — a silently wrong program.
BEZEL_TEST(sema_static_interface_member_on_interface_name_11372,
           interface_name_static_int_call_is_rejected_spec_11_8) {
    auto r = runAot(R"bzl(module M;
public interface IP
  static method Zero(): int;
end IP;
public class Program
  public static method Main(): int
    var z := IP.Zero();
    Console.WriteLine(z);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(
            r, "cannot call the static member `Zero` on the interface `IP`"));
}

// The method-group spelling (§27.6): the READ of the static member, not a
// call. On the base this compiled and segfaulted.
BEZEL_TEST(sema_static_interface_member_on_interface_name_11372,
           interface_name_static_method_group_is_rejected_spec_11_8) {
    auto r = runAot(R"bzl(module M;
public interface IP
  static method Make(): owned Widget;
end IP;
public class Widget
  public Value: int;
  public constructor() Value := 7; end constructor;
end Widget;
public class Program
  public static method Main(): int
    var f := IP.Make;
    var w := f();
    Console.WriteLine(w.Value);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRefusal));
}

// An ALIAS of the interface's name reaches the same member.
BEZEL_TEST(sema_static_interface_member_on_interface_name_11372,
           interface_alias_static_call_is_rejected_spec_11_8) {
    auto r = runAot(R"bzl(module M;
public interface IP
  static method Make(): owned Widget;
end IP;
type Alias := IP;
public class Widget
  public Value: int;
  public constructor() Value := 7; end constructor;
end Widget;
public class Program
  public static method Main(): int
    var w := Alias.Make();
    Console.WriteLine(w.Value);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRefusal));
}

// A GENERIC interface's CONSTRUCTED head (`IP<int>.Make()`) reaches the
// member the same way.
BEZEL_TEST(sema_static_interface_member_on_interface_name_11372,
           generic_interface_head_static_call_is_rejected_spec_11_8) {
    auto r = runAot(R"bzl(module M;
public interface IP<T>
  static method Zero(): int;
end IP;
public class Program
  public static method Main(): int
    var z := IP<int>.Zero();
    Console.WriteLine(z);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(
            r, "cannot call the static member `Zero` on the interface `IP`"));
}

// An interface that EXTENDS another interface reaches the inherited static
// member through its own name.
BEZEL_TEST(sema_static_interface_member_on_interface_name_11372,
           derived_interface_static_call_is_rejected_spec_11_8) {
    auto r = runAot(R"bzl(module M;
public interface IBase
  static method Make(): owned Widget;
end IBase;
public interface IDerived: IBase
end IDerived;
public class Widget
  public Value: int;
  public constructor() Value := 7; end constructor;
end Widget;
public class Program
  public static method Main(): int
    var w := IDerived.Make();
    Console.WriteLine(w.Value);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(
            r,
            "cannot call the static member `Make` on the interface "
            "`IDerived`"));
}

// BOUNDARY CONTROL 1 — a CONFORMING type's own static member. §11.8's
// contract is satisfied by the conforming type, which HAS a body: the
// refusal must not reach it. Red under a fix that refuses every static member
// reached through a type name.
BEZEL_TEST(sema_static_interface_member_on_interface_name_11372,
           conforming_class_static_call_still_compiles_spec_11_8) {
    auto r = runAot(R"bzl(module M;
public interface IP
  static method Make(): owned Widget;
end IP;
public class Widget
  public Value: int;
  public constructor() Value := 7; end constructor;
end Widget;
public class Maker: IP
  public static method Make(): owned Widget
    return new Widget();
  end Make;
end Maker;
public class Program
  public static method Main(): int
    var w := Maker.Make();
    Console.WriteLine(w.Value);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}

// BOUNDARY CONTROL 2 — dispatch through a TYPE PARAMETER constrained by the
// interface (§11.8's "dispatch through the type parameter"). The member is
// the conforming type's member reached through the parameter: the refusal
// must not reach it. Red under a fix that refuses a static member whose
// DECLARING type is an interface without asking whether the receiver is a
// type name.
BEZEL_TEST(sema_static_interface_member_on_interface_name_11372,
           type_parameter_static_call_still_compiles_spec_11_8) {
    auto r = runAot(R"bzl(module M;
public interface IP
  static method Make(): owned Widget;
end IP;
public class Widget
  public Value: int;
  public constructor() Value := 7; end constructor;
end Widget;
public class Maker: IP
  public static method Make(): owned Widget
    return new Widget();
  end Make;
end Maker;
public class Program
  public static method Helper<T>(x: T): owned Widget where T: IP
    return T.Make();
  end Helper;
  public static method Main(): int
    var w := Helper(new Maker());
    Console.WriteLine(w.Value);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}
