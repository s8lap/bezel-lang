// #11143: a generic class of another module, called through its interface (§11.1,
// §11.2, §2.8.2, v0.377). The module that makes the instance builds its dispatch
// table.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotModules;

// The object holds a `T`, so its layout is not the one that the library compiled.
// The method that returns `T` had a null slot, and the call jumped to it.
BEZEL_TEST(xmod_generic_class_interface_slots_11143,
           method_returns_the_type_argument_spec_11_2) {
    auto r = runAotModules({{"Lib", R"BZ(
module Lib;
public interface IProducer<T>
  method Make(): T;
end IProducer;
public class Box<T>: IProducer<T>
  private _item: T;
  public constructor(item: T)
    _item := item;
  end constructor;
  public method Make(): T => _item;
end Box;
)BZ"},
                            {"App", R"BZ(
module App;
import Lib;
public class Dog
  public method Name(): string => "dog";
end Dog;
public class Program
  public static method Main()
    using var d := new Dog();
    using var dogs := new Box<Dog>(d);
    using var texts := new Box<string>("a" + "b");
    using var numbers := new Box<long>(5000000000L);
    var p: IProducer<Dog> := dogs;
    var q: IProducer<string> := texts;
    var n: IProducer<long> := numbers;
    Console.WriteLine($"{p.Make().Name()} {q.Make()} {n.Make()}");
  end Main;
end Program;
)BZ"}},
                           "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("dog ab 5000000000\n"));
}

// One table for each instantiation that the class lists. With one table for both,
// the call through `ISink<string>` read the string as an `Animal`.
BEZEL_TEST(xmod_generic_class_interface_slots_11143,
           two_instantiations_of_one_interface_spec_11_1) {
    auto r = runAotModules({{"Lib", R"BZ(
module Lib;
public interface ISink<T>
  method Put(x: T): string;
end ISink;
public class Animal
  public method Name(): string => "animal";
end Animal;
public class Both<T>: ISink<T>, ISink<string> where T: Animal
  public method Put(x: T): string => "T " + x.Name();
  public method Put(x: string): string => "string " + x;
end Both;
)BZ"},
                            {"App", R"BZ(
module App;
import Lib;
public class Program
  public static method Main()
    using var k := new Both<Animal>();
    using var a := new Animal();
    var s: ISink<Animal> := k;
    var t: ISink<string> := k;
    Console.WriteLine(s.Put(a) + ", " + t.Put("x"));
  end Main;
end Program;
)BZ"}},
                           "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("T animal, string x\n"));
}

// A computed property had a null slot too, whatever its type, where the layout
// moves. An automatic property and an indexer still have (#11143).
BEZEL_TEST(xmod_generic_class_interface_slots_11143,
           computed_property_spec_23_2) {
    auto r = runAotModules({{"Lib", R"BZ(
module Lib;
public interface IHolds<T>
  readonly property Item: T;
  readonly property Count: int;
end IHolds;
public class Holder<T>: IHolds<T>
  private _item: T;
  private _count: int := 3;
  public constructor(item: T)
    _item := item;
  end constructor;
  public virtual property Item: T => _item;
  public property Count: int => _count;
end Holder;
)BZ"},
                            {"App", R"BZ(
module App;
import Lib;
public class Program
  public static method Main()
    using var texts := new Holder<string>("a" + "b");
    using var numbers := new Holder<long>(5000000000L);
    var c: IHolds<string> := texts;
    var d: IHolds<long> := numbers;
    Console.WriteLine($"{c.Item} {c.Count} {d.Item} {d.Count}");
  end Main;
end Program;
)BZ"}},
                           "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("ab 3 5000000000 3\n"));
}

// The slot of an expression-bodied property holds the value at the property's
// type: `T?` at a value type, and a widened number (§5.1, §7.2). The program did
// not compile, also when nothing reads the property.
BEZEL_TEST(xmod_generic_class_interface_slots_11143,
           expression_property_converts_its_value_spec_23_2) {
    auto r = runAotModules({{"Lib", R"BZ(
module Lib;
public interface IHolder<T>
  readonly property Item: T?;
  readonly property None: T?;
  readonly property Size: long;
end IHolder;
public class Holder<T>: IHolder<T>
  private _item: T;
  private _size: uint := 4000000000u;
  public constructor(item: T)
    _item := item;
  end constructor;
  public property Item: T? => _item;
  public property None: T? => null;
  public property Size: long => _size;
end Holder;
)BZ"},
                            {"App", R"BZ(
module App;
import Lib;
public class Program
  public static method Main()
    using var k := new Holder<long>(5000000000L);
    var h: IHolder<long> := k;
    Console.WriteLine($"{(h.Item ?? 1L)} {(h.None ?? 2L)} {h.Size}");
  end Main;
end Program;
)BZ"}},
                           "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5000000000 2 4000000000\n"));
}
