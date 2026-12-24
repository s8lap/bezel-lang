//! case: s12_7_0081
//! doc: spec
//! section: 12.7
//! title: an is test in a generic method follows variance at the substituted target
//! rule: It succeeds when the value's runtime type conforms to the interface (§14.2), or
//!   conforms to an instantiation of it that §12.9 converts to the target.
//! cites: 12.7, 12.9, 3.6
//! expect: run
//! output: True
//!   True
//! issue: 10987
module Conf;

public class Animal
end Animal;

public class Dog: Animal
end Dog;

public interface IProducer<out T>
  method Make(): T;
end IProducer;

public interface ISink<in T>
  method Put(x: T): int;
end ISink;

public class Kennel: IProducer<Dog>, ISink<Animal>
  private owned _dog: Dog := new Dog();

  public method Make(): Dog => _dog;

  public method Put(x: Animal): int => 5;
end Kennel;

public class Tests
  public static method Is<R>(o: Object): bool => o is R;
end Tests;

public class Program
  public static method Main()
    using var k := new Kennel();
    Console.WriteLine(Tests.Is<IProducer<Animal>>(k));
    Console.WriteLine(Tests.Is<IProducer<Dog>>(k));
  end Main;
end Program;
