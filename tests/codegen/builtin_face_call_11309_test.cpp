// Codegen — the call `x.M(..)` of a member that a built-in interface declares,
// where that interface bounds the type parameter `x` has (§14.2: "T's surface
// includes IFoo's members") or the interface of `x` extends it (§11.2).
// #11309: `Subscribe` of the event faces (stdlib §6.5). The object answers the
// call from its itmap, so every row checks what the member did.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotModules;

namespace {

const char* const kHead = R"BZ(module M;
import System;
import System.Threading.Tasks;
)BZ";

// A user class that lists the face `base` over the stdlib source it owns.
std::string tick(const std::string& base) {
    return "public class Tick: " + base + R"BZ(
  private owned readonly _s: EventSource<int> := new EventSource<int>();
  public method Subscribe(scoped handler: (int) -> ()): owned Subscription
    Console.WriteLine("tick");
    return _s.Subscribe(handler);
  end Subscribe;
  public method Fire(n: int) _s.Raise(n); end Fire;
end Tick;
)BZ";
}

std::string main_(const std::string& body) {
    return "public class Program\n  public static method Main(): int\n" + body +
           "    return 0;\n  end Main;\nend Program;\n";
}

std::string mainAsync(const std::string& body) {
    return "public class Program\n  public static async method Main(): Task\n" +
           body + "  end Main;\nend Program;\n";
}

const char* const kOnBound = R"BZ(
public class U
  public static method On<E>(e: E): owned Subscription where E: IEvent<int>
    return e.Subscribe(lambda(x) => Console.WriteLine(x));
  end On;
end U;
)BZ";

std::string run(const std::string& src) {
    auto r = runAot(kHead + src);
    return r.ran ? r.stdoutText : "<did-not-run>";
}

bool refusedWith(const std::string& src, const char* message) {
    auto r = runAot(kHead + src);
    return failedAtCompileTimeWithRealLocation(r) &&
           diagnosticMessageContains(r, message);
}

std::string times(int n, const std::string& s) {
    std::string out;
    for (int i = 0; i < n; ++i) out += s;
    return out;
}

}  // namespace

// #11309. The bound is the face; the argument is a user class, then a stdlib
// source, then a value whose type is the face itself.
BEZEL_TEST(codegen_builtin_face_call_11309, subscribe_through_bound_spec_14_2) {
    BEZEL_EXPECT_EQ(run(tick("IEvent<int>") + kOnBound +
                        main_("    using var a := new Tick();\n"
                              "    using var b := new EventSource<int>();\n"
                              "    var c: IEvent<int> := a;\n"
                              "    using var sa := U.On(a);\n"
                              "    using var sb := U.On(b);\n"
                              "    using var sc := U.On(c);\n"
                              "    a.Fire(1);\n    b.Raise(2);\n")),
                    "tick\ntick\n1\n1\n2\n");
}

BEZEL_TEST(codegen_builtin_face_call_11309,
           subscribe_on_extending_interface_spec_11_2) {
    BEZEL_EXPECT_EQ(run("public interface IA: IEvent<int>\nend IA;\n"
                        "public interface IB: IA\nend IB;\n" +
                        tick("IB") + R"BZ(
public class U
  public static method On(e: IB): owned Subscription
    return e.Subscribe(lambda(x) => Console.WriteLine(x));
  end On;
  public static method OnBound<E>(e: E): owned Subscription where E: IB
    return e.Subscribe(lambda(x) => Console.WriteLine(x + 10));
  end OnBound;
end U;
)BZ" + main_("    using var a := new Tick();\n"
             "    using var s := U.On(a);\n"
             "    using var s2 := U.OnBound(a);\n"
             "    a.Fire(1);\n")),
                    "tick\ntick\n1\n11\n");
}

BEZEL_TEST(codegen_builtin_face_call_11309,
           async_subscribe_through_bound_stdlib_6_5) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class U
  static async method H(x: int): Task
    Console.WriteLine(x);
  end H;
  public static method On<E>(e: E): owned Subscription where E: IAsyncEvent<int>
    return e.Subscribe(U.H);
  end On;
end U;
)BZ" + mainAsync("    using var a := new AsyncEventSource<int>();\n"
                 "    using var s := U.On(a);\n"
                 "    await a.RaiseAsync(5);\n")),
                    "5\n");
}

// The handler borrows its captures and the subscription ends the borrow: no
// handler, cell or subscription is left after 200 turns.
BEZEL_TEST(codegen_builtin_face_call_11309,
           capturing_handler_leaves_nothing_spec_28_14) {
    JitResult r = runAotChecked(kHead + tick("IEvent<int>") + R"BZ(
public class U
  public static method Sum<E>(e: E, t: Tick): int where E: IEvent<int>
    var sum := 0;
    if true then
      using var s := e.Subscribe(lambda(x) => do sum := sum + x; end);
      t.Fire(3);
      t.Fire(4);
    end;
    return sum;
  end Sum;
end U;
)BZ" + main_("    using var a := new Tick();\n"
             "    var total := 0;\n"
             "    for var i in 0 ..< 200 do\n"
             "      total := total + U.Sum(a, a);\n"
             "    end;\n"
             "    Console.WriteLine(total);\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, times(200, "tick\n") + "1400\n");
}

// stdlib §6.5: a handler of the shared pair captures nothing, "a constrained
// generic receiver included" (§28.14).
BEZEL_TEST(codegen_builtin_face_call_11309,
           shared_event_handler_through_bound_is_capture_free_spec_28_14) {
    BEZEL_EXPECT_TRUE(refusedWith(R"BZ(
public class U
  public static method On<E>(e: E, k: int): owned Subscription where E: ISharedEvent<int>
    return e.Subscribe(lambda(x) => Console.WriteLine(x + k));
  end On;
end U;
)BZ" + main_(""),
                                  "must be capture-free"));
}

// An untyped handler parameter has the payload type of the face, so a property
// of the payload is read, not left at zero.
BEZEL_TEST(codegen_builtin_face_call_11309,
           untyped_handler_parameter_has_payload_type_spec_27_4) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class Bx(V: int)
  public property Val: int => V;
end Bx;
public class U
  public static method On(e: IEvent<Bx>): owned Subscription
    return e.Subscribe(lambda(x) => Console.WriteLine(x.Val));
  end On;
end U;
)BZ" + main_("    using var b := new Bx(7);\n"
             "    using var src := new EventSource<Bx>();\n"
             "    using var s := U.On(src);\n"
             "    src.Raise(b);\n")),
                    "7\n");
}

BEZEL_TEST(codegen_builtin_face_call_11309, wrong_argument_count_spec_22_5) {
    BEZEL_EXPECT_TRUE(refusedWith(
        "public class U\n"
        "  public static method F<E>(e: E): owned Subscription where E: IEvent<int>\n"
        "    return e.Subscribe();\n  end F;\nend U;\n" + main_(""),
        "`Subscribe` of `IEvent` takes 1 argument(s), but the call supplies 0"));
}

// §11.1: a class that lists the face at two instantiations answers each with its
// own member, also where the arguments are built-in classes.
BEZEL_TEST(codegen_builtin_face_call_11309,
           two_instantiations_at_builtin_classes_spec_11_1) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class Two: IEvent<ArgumentException>, IEvent<TimeoutException>
  private owned readonly _a: EventSource<ArgumentException> := new EventSource<ArgumentException>();
  private owned readonly _t: EventSource<TimeoutException> := new EventSource<TimeoutException>();
  public method Subscribe(scoped handler: (ArgumentException) -> ()): owned Subscription
    Console.WriteLine("argument");
    return _a.Subscribe(handler);
  end Subscribe;
  public method Subscribe(scoped handler: (TimeoutException) -> ()): owned Subscription
    Console.WriteLine("timeout");
    return _t.Subscribe(handler);
  end Subscribe;
end Two;
public class U
  public static method OnA<E>(e: E): owned Subscription where E: IEvent<ArgumentException>
    return e.Subscribe(lambda(x) => Console.WriteLine(x.Message));
  end OnA;
  public static method OnT<E>(e: E): owned Subscription where E: IEvent<TimeoutException>
    return e.Subscribe(lambda(x) => Console.WriteLine(x.Message));
  end OnT;
end U;
)BZ" + main_("    using var two := new Two();\n"
             "    using var a := U.OnA(two);\n"
             "    using var t := U.OnT(two);\n")),
                    "argument\ntimeout\n");
}

// §7.5, §27: only the plain call is lowered through a bound. The refusal says
// so, and does not ask for the bound that is there.
BEZEL_TEST(codegen_builtin_face_call_11309, other_forms_refused_spec_14_2) {
    for (const char* use : {"using var s := e?.Subscribe(lambda(x: int) => Console.WriteLine(x));",
                            "var f := e.Subscribe;"})
        BEZEL_EXPECT_TRUE(refusedWith(
            "public class U\n  public static method F<E>(e: E?): () where E: IEvent<int>\n"
            "    if e = null then return; end;\n    " + std::string(use) +
                "\n  end F;\nend U;\n" + main_(""),
            "only the call `x.Subscribe(..)` is"));
}

// §2.5: the interface and the class come from another module.
BEZEL_TEST(codegen_builtin_face_call_11309,
           imported_interface_and_class_spec_2_5) {
    std::vector<ModuleSource> mods;
    mods.push_back(
        {"Lib", "module Lib;\nimport System;\nimport System.Threading.Tasks;\n"
                "public interface ITick: IEvent<int>\nend ITick;\n" +
                    tick("ITick")});
    mods.push_back({"App", R"BZ(module App;
import System;
import System.Threading.Tasks;
import Lib;
public class U
  public static method On(e: ITick): owned Subscription
    return e.Subscribe(lambda(x) => Console.WriteLine(x));
  end On;
  public static method OnBound<E>(e: E): owned Subscription where E: ITick
    return e.Subscribe(lambda(x) => Console.WriteLine(x + 10));
  end OnBound;
end U;
)BZ" + mainAsync("    using var a := new Tick();\n"
                 "    using var s := U.On(a);\n"
                 "    using var s2 := U.OnBound(a);\n"
                 "    a.Fire(1);\n")});
    auto r = runAotModules(mods, "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "tick\ntick\n1\n11\n");
}
