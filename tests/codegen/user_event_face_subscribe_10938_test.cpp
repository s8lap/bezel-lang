// Codegen — `Subscribe` on a value of an event face (stdlib §6.5) runs the
// member of the object the value holds (#10938).
//
// §11.2 lets a user class implement `IEvent<T>`, `IAsyncEvent<T>` and
// `ISharedEvent<T>`, and stdlib §6.5 says how its `Subscribe` keeps the
// handler: "only by returning a forward on a source it owns". The call through
// the face registered the handler on the object as if it were a stdlib source,
// and the program read memory that is no source.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

const char* const kTick = R"BZ(
public class Tick: IEvent<int>
  private owned readonly _s: EventSource<int> := new EventSource<int>();
  public virtual method Subscribe(scoped handler: (int) -> ()): owned Subscription
    Console.WriteLine("tick");
    return _s.Subscribe(handler);
  end Subscribe;
  public method Fire(n: int) _s.Raise(n); end Fire;
end Tick;
)BZ";

const char* const kGen = R"BZ(
public class Gen<T>: IEvent<T>
  private owned readonly _s: EventSource<T> := new EventSource<T>();
  public method Subscribe(scoped handler: (T) -> ()): owned Subscription
    Console.WriteLine("gen");
    return _s.Subscribe(handler);
  end Subscribe;
  public method Fire(v: T) _s.Raise(v); end Fire;
end Gen;
)BZ";

std::string main_(const std::string& body) {
    return "class C\n  public static method Main(): int\n" + body +
           "    return 0;\n  end Main;\nend C;\n";
}

std::string run(const std::string& decls, const std::string& body) {
    auto r = runAot("module M;\nimport System;\nimport System.Threading.Tasks;\n" +
                    decls + main_(body));
    return r.ran ? r.stdoutText : "<did-not-run>";
}

}  // namespace

BEZEL_TEST(codegen_user_event_face_subscribe_10938,
           user_class_through_ievent_stdlib_6_5) {
    BEZEL_EXPECT_EQ(run(kTick,
                        "    using var t := new Tick();\n"
                        "    var e: IEvent<int> := t;\n"
                        "    for var i in 0..2 do\n"
                        "      using var s := e.Subscribe(lambda(x) => Console.WriteLine(x));\n"
                        "      t.Fire(i);\n"
                        "    end;\n"
                        "    t.Fire(9);\n"),
                    "tick\n0\ntick\n1\ntick\n2\n");
}

// §12.5: the call dispatches on the dynamic type, a stdlib source included.
BEZEL_TEST(codegen_user_event_face_subscribe_10938,
           override_and_stdlib_source_at_one_site_spec_12_5) {
    BEZEL_EXPECT_EQ(run(std::string(kTick) + R"BZ(
public class Late: Tick
  private owned readonly _l: EventSource<int> := new EventSource<int>();
  public override method Subscribe(scoped handler: (int) -> ()): owned Subscription
    Console.WriteLine("late");
    return _l.Subscribe(handler);
  end Subscribe;
  public method FireLate() _l.Raise(8); end FireLate;
end Late;
class U
  public static method On(e: IEvent<int>): owned Subscription
    return e.Subscribe(lambda(x) => Console.WriteLine(x));
  end On;
end U;
)BZ",
                        "    using var a := new Tick();\n"
                        "    using var b := new Late();\n"
                        "    using var c := new EventSource<int>();\n"
                        "    using var sa := U.On(a);\n"
                        "    using var sb := U.On(b);\n"
                        "    using var sc := U.On(c);\n"
                        "    a.Fire(1);\n    b.FireLate();\n    c.Raise(3);\n"),
                    "tick\nlate\n1\n8\n3\n");
}

BEZEL_TEST(codegen_user_event_face_subscribe_10938,
           user_class_through_iasyncevent_stdlib_6_5) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class Slow: IAsyncEvent<int>
  private owned readonly _s: AsyncEventSource<int> := new AsyncEventSource<int>();
  public method Subscribe(scoped handler: (int) -> Task): owned Subscription
    Console.WriteLine("slow");
    return _s.Subscribe(handler);
  end Subscribe;
end Slow;
)BZ",
                        "    using var t := new Slow();\n"
                        "    var e: IAsyncEvent<int> := t;\n"
                        "    using var s := e.Subscribe(async lambda(x) => Console.WriteLine(x));\n"),
                    "slow\n");
}

BEZEL_TEST(codegen_user_event_face_subscribe_10938,
           user_class_through_isharedevent_stdlib_6_5) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class Bus: ISharedEvent<int>
  public static readonly Src: SharedEventSource<int> := new SharedEventSource<int>();
  static method H(x: int) Console.WriteLine(x + 100); end H;
  public method Subscribe(handler: (int) -> ()): owned Subscription
    return Bus.Src.Subscribe(Bus.H);
  end Subscribe;
end Bus;
)BZ",
                        "    using var b := new Bus();\n"
                        "    var e: ISharedEvent<int> := b;\n"
                        "    using var s := e.Subscribe(lambda(x: int) => Console.WriteLine(x));\n"
                        "    Bus.Src.Raise(4);\n"),
                    "104\n");
}

// §11.1: a class may list an interface at several instantiations; a view runs
// the member of its own.
BEZEL_TEST(codegen_user_event_face_subscribe_10938,
           two_instantiations_spec_11_1) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class Two: IEvent<int>, IEvent<string>
  private owned readonly _a: EventSource<int> := new EventSource<int>();
  private owned readonly _b: EventSource<string> := new EventSource<string>();
  public method Subscribe(scoped handler: (int) -> ()): owned Subscription
    return _a.Subscribe(handler);
  end Subscribe;
  public method Subscribe(scoped handler: (string) -> ()): owned Subscription
    return _b.Subscribe(handler);
  end Subscribe;
  public method Fire()
    _a.Raise(1);
    _b.Raise("s");
  end Fire;
end Two;
)BZ",
                        "    using var w := new Two();\n"
                        "    var a: IEvent<int> := w;\n"
                        "    var b: IEvent<string> := w;\n"
                        "    using var s := b.Subscribe(lambda(x) => Console.WriteLine(x));\n"
                        "    w.Fire();\n"
                        "    using var s2 := a.Subscribe(lambda(x) => Console.WriteLine(x));\n"
                        "    w.Fire();\n"),
                    "s\n1\ns\n");
}

BEZEL_TEST(codegen_user_event_face_subscribe_10938,
           generic_class_and_generic_base_spec_14_1) {
    BEZEL_EXPECT_EQ(run(std::string(kGen) + R"BZ(
public class Named: Gen<string>
end Named;
)BZ",
                        "    using var g := new Gen<long>();\n"
                        "    using var n := new Named();\n"
                        "    var a: IEvent<long> := g;\n"
                        "    var b: IEvent<string> := n;\n"
                        "    using var s := a.Subscribe(lambda(x) => Console.WriteLine(x));\n"
                        "    using var s2 := b.Subscribe(lambda(x) => Console.WriteLine(x));\n"
                        "    g.Fire(5000000000L);\n    n.Fire(\"n\");\n"),
                    "gen\ngen\n5000000000\nn\n");
}

// §12.9: `IEvent<out T>`, so a view may name a base of the payload type.
BEZEL_TEST(codegen_user_event_face_subscribe_10938,
           covariant_view_spec_12_9) {
    BEZEL_EXPECT_EQ(run(std::string(kGen) + R"BZ(
public class Animal
  public readonly Name: string := "an";
end Animal;
public class Dog: Animal
end Dog;
)BZ",
                        "    using var d := new Dog();\n"
                        "    using var g := new Gen<Dog>();\n"
                        "    var e: IEvent<Animal> := g;\n"
                        "    using var s := e.Subscribe(lambda(x) => Console.WriteLine(x.Name));\n"
                        "    g.Fire(d);\n"),
                    "gen\nan\n");
}

// §2.5: the classes come from another module, a generic one included.
BEZEL_TEST(codegen_user_event_face_subscribe_10938,
           imported_classes_spec_2_5) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", std::string("module Lib;\nimport System;\n") +
                               kTick + kGen});
    mods.push_back(
        {"App", "module App;\nimport System;\nimport Lib;\n" +
                    main_("    using var t := new Tick();\n"
                          "    using var g := new Gen<string>();\n"
                          "    var a: IEvent<int> := t;\n"
                          "    var b: IEvent<string> := g;\n"
                          "    using var s := a.Subscribe(lambda(x) => Console.WriteLine(x));\n"
                          "    using var s2 := b.Subscribe(lambda(x) => Console.WriteLine(x));\n"
                          "    t.Fire(2);\n    g.Fire(\"g\");\n")});
    auto r = runAotModules(mods, "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "tick\ngen\n2\ng\n");
}

// §11.2 matches a member by its parameter types: a handler of another payload
// is no implementation of the face's `Subscribe`.
BEZEL_TEST(codegen_user_event_face_subscribe_10938,
           handler_of_another_payload_refused_spec_11_2) {
    auto r = runAot(R"BZ(
module M;
import System;
public class Bad: IEvent<int>
  private owned readonly _s: EventSource<string> := new EventSource<string>();
  public method Subscribe(scoped handler: (string) -> ()): owned Subscription
    return _s.Subscribe(handler);
  end Subscribe;
end Bad;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ");
    BEZEL_EXPECT_FALSE(r.ran);
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("does not implement inherited abstract member `Subscribe` "
                   "of interface `IEvent`") != std::string::npos)
            found = true;
    BEZEL_EXPECT_TRUE(found);
}
