// Type tests against an interface follow variance (#10987, §12.7 *Interface
// targets*, v0.377): "It succeeds when the value's runtime type conforms to the
// interface (§14.2), or conforms to an instantiation of it that §12.9 converts
// to the target." The patterns of §19.3 and the `catch` arms of §31.2.1 ask the
// same question. A call through the tested type then runs the member that the
// class wrote for the instantiation that converts (§11.1), so the rows call.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

const std::string kTypes = R"BZ(
module M;
public class Animal
  public virtual method Name(): string => "animal";
end Animal;
public class Dog: Animal
  public override method Name(): string => "dog";
end Dog;
public class Pup: Dog
  public override method Name(): string => "pup";
end Pup;
public interface IProducer<out T>
  method Make(): T;
end IProducer;
public interface ISink<in T>
  method Put(x: T): string;
end ISink;
)BZ";

std::string run(const std::string& program) {
    auto r = runAot(kTypes + program);
    if (!r.ran || r.exitCode != 0)
        return "exit " + std::to_string(r.exitCode) + ": " + r.stdoutText;
    return r.stdoutText;
}

}  // namespace

// Both directions, and the three ways to write the test. The class conforms to
// neither tested type itself.
BEZEL_TEST(type_test_interface_variance_10987, is_as_and_patterns_spec_12_7) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class Kennel: IProducer<Dog>, ISink<Animal>
  private owned _dog: Dog := new Dog();
  public method Make(): Dog => _dog;
  public method Put(x: Animal): string => "put " + x.Name();
end Kennel;
public class Program
  public static method Main()
    using var k := new Kennel();
    using var p := new Pup();
    var o: Object := k;
    Console.WriteLine($"{o is IProducer<Animal>} {o is not ISink<Dog>}");
    Console.WriteLine($"{o is IProducer<Pup>} {o is ISink<Object>}");
    var a := o as IProducer<Object>;
    Console.WriteLine($"{a is not null}");
    Console.WriteLine((case o of
      var s: ISink<Object> => "wrong",
      var s: ISink<Pup> => s.Put(p),
      _ => "none"));
    Console.WriteLine((case o of var m: IProducer<Animal> => m.Make().Name(), _ => "none"));
  end Main;
end Program;
)BZ"),
                    std::string("True False\nFalse False\nTrue\nput pup\ndog\n"));
}

// The class has one table of members for each instantiation. The call through
// `ISink<Dog>`, which it does not list, ran the member of the first listed one
// and read the object as an `int`, also after a plain conversion.
BEZEL_TEST(type_test_interface_variance_10987, two_instantiations_answer_through_the_one_that_converts_spec_11_1) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class Both: ISink<int>, ISink<Animal>
  public method Put(x: int): string => $"int {x}";
  public method Put(x: Animal): string => "animal " + x.Name();
end Both;
public class Program
  public static method Main()
    using var k := new Both();
    using var d := new Dog();
    var s: ISink<Dog> := k;
    Console.WriteLine(s.Put(d));
    var put := s.Put;
    Console.WriteLine(put(d));
    var o: Object := k;
    Console.WriteLine((case o of var t: ISink<Dog> => t.Put(d), _ => "none"));
    Console.WriteLine((case o of var t: ISink<int> => t.Put(7), _ => "none"));
  end Main;
end Program;
)BZ"),
                    std::string("animal dog\nanimal dog\nanimal dog\nint 7\n"));
}

// §12.9 applies to an argument that is itself a variant interface, the other way
// round below `in`; a nullable argument converts from the non-null view only.
BEZEL_TEST(type_test_interface_variance_10987, nested_and_nullable_arguments_spec_12_9) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class Words: IProducer<Dog?>, ISink<ISink<Dog>>
  public method Make(): Dog? => null;
  public method Put(x: ISink<Dog>): string => "words";
end Words;
public class Numbers: IProducer<int>
  public method Make(): int => 1;
end Numbers;
public class Program
  public static method Main()
    using var w := new Words();
    using var n := new Numbers();
    var a: Object := w;
    var b: Object := n;
    Console.WriteLine($"{a is ISink<ISink<Animal>>} {a is ISink<ISink<Pup>>}");
    Console.WriteLine($"{a is IProducer<Animal?>} {a is IProducer<Animal>}");
    Console.WriteLine($"{b is IProducer<int?>} {b is IProducer<Object>}");
  end Main;
end Program;
)BZ"),
                    std::string("True False\nTrue False\nFalse False\n"));
}

// The answer belongs to the instantiation of the class, and to the type in the
// box of a value. In a generic body the operand is the value itself.
BEZEL_TEST(type_test_interface_variance_10987, instantiations_of_a_generic_class_and_a_value_type_spec_12_7) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class Box<T>: IProducer<T> where T: class
  private _item: T;
  public constructor(item: T)
    _item := item;
  end constructor;
  public method Make(): T => _item;
end Box;
public record Tag(N: int): ISink<Animal>
  public method Put(x: Animal): string => $"{this.N} " + x.Name();
end Tag;
public class Tests
  public static method Is<V, R>(v: V): bool => v is R;
end Tests;
public class Program
  public static method Main()
    using var d := new Dog();
    using var dogs := new Box<Dog>(d);
    using var texts := new Box<string>("x");
    var a: Object := dogs;
    var b: Object := texts;
    Console.WriteLine($"{a is IProducer<Animal>} {b is IProducer<Animal>}");
    var t := new Tag(4);
    var c: Object := t;
    Console.WriteLine((case c of var s: ISink<Dog> => s.Put(d), _ => "none"));
    Console.WriteLine($"{(Tests.Is<Tag, ISink<Dog>>(t))} {(Tests.Is<Tag, ISink<Object>>(t))}");
  end Main;
end Program;
)BZ"),
                    std::string("True False\n4 dog\nTrue False\n"));
}

// "The arm takes exactly the throwables for which an `is` test against that
// interface succeeds."
BEZEL_TEST(type_test_interface_variance_10987, catch_arm_spec_31_2_1) {
    BEZEL_EXPECT_EQ(run(R"BZ(
public class DogError: Exception, IProducer<Dog>, ISink<Animal>
  private owned _dog: Dog := new Dog();
  public constructor(m: string)
    base(m);
  end constructor;
  public method Make(): Dog => _dog;
  public method Put(x: Animal): string => this.Message + x.Name();
end DogError;
public class Program
  static method Made(e: Exception): string => (case e of
    var p: IProducer<Animal> => p.Make().Name(),
    _ => "none");
  public static method Main()
    try
      throw new DogError("x");
    catch
      var e: IProducer<Pup> => Console.WriteLine("wrong"),
      var e: IProducer<Animal> => Console.WriteLine(Program.Made(e)),
      Exception => Console.WriteLine("other")
    end;
    try
      throw new DogError("x");
    catch
      ISink<Object> => Console.WriteLine("wrong"),
      ISink<Dog> => Console.WriteLine("sink of dogs"),
      Exception => Console.WriteLine("other")
    end;
  end Main;
end Program;
)BZ"),
                    std::string("dog\nsink of dogs\n"));
}
