// #10987 (§12.7 *Interface targets*, §12.9, v0.377), across modules: a type test
// follows variance when the module that made the value has never seen the tested
// instantiation, and when the module that tests has never seen the value's type.
// The local rows are in tests/codegen/type_test_interface_variance_10987_test.cpp.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

const ModuleSource kLib{"Shapes", R"BZ(
module Shapes;
public class Animal
  public virtual method Name(): string => "animal";
end Animal;
public class Dog: Animal
  public override method Name(): string => "dog";
end Dog;
public interface IProducer<out T>
  method Make(): T;
end IProducer;
public interface ISink<in T>
  method Put(x: T): string;
end ISink;
public class Both: ISink<int>, ISink<Animal>
  public method Put(x: int): string => $"int {x}";
  public method Put(x: Animal): string => "animal " + x.Name();
end Both;
public class Box<T>: IProducer<T> where T: class
  private _item: T;
  public constructor(item: T)
    _item := item;
  end constructor;
  public method Make(): T => _item;
end Box;
public class Tests
  public static method Name(o: Object): string => (case o of
    var p: IProducer<Animal> => p.Make().Name(),
    _ => "none");
end Tests;
)BZ"};

std::string run(const ModuleSource& app) {
    auto r = runAotModules({kLib, app}, "App");
    if (!r.ran || r.exitCode != 0)
        return "exit " + std::to_string(r.exitCode) + ": " + r.stdoutText;
    return r.stdoutText;
}

}  // namespace

// `Pup` is a type of the application, so the library cannot have listed
// `ISink<Pup>` for `Both`; the second table of `Both` still answers the call.
BEZEL_TEST(xmod_type_test_interface_variance_10987,
           value_type_of_the_library_spec_12_7) {
    BEZEL_EXPECT_EQ(run({"App", R"BZ(
module App;
import Shapes;
public class Pup: Dog
  public override method Name(): string => "pup";
end Pup;
public class Program
  public static method Main()
    using var k := new Both();
    using var p := new Pup();
    using var b := new Box<Pup>(p);
    var o: Object := k;
    Console.WriteLine((case o of var s: ISink<Pup> => s.Put(p), _ => "none"));
    Console.WriteLine($"{o is ISink<Object>}");
    var q: Object := b;
    Console.WriteLine($"{q is IProducer<Dog>} {q is IProducer<string>}");
  end Main;
end Program;
)BZ"}),
                    std::string("animal pup\nFalse\nTrue False\n"));
}

// The library tests a value whose class only the application knows.
BEZEL_TEST(xmod_type_test_interface_variance_10987,
           value_type_of_the_application_spec_12_7) {
    BEZEL_EXPECT_EQ(run({"App", R"BZ(
module App;
import Shapes;
public class Cat: Animal
  public override method Name(): string => "cat";
end Cat;
public class Cats: IProducer<Cat>
  private owned _cat: Cat := new Cat();
  public method Make(): Cat => _cat;
end Cats;
public class Texts: IProducer<string>
  public method Make(): string => "text";
end Texts;
public class Program
  public static method Main()
    using var c := new Cats();
    using var t := new Texts();
    Console.WriteLine(Tests.Name(c) + " " + Tests.Name(t));
  end Main;
end Program;
)BZ"}),
                    std::string("cat none\n"));
}
