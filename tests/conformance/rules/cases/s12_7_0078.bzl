//! case: s12_7_0078
//! doc: spec
//! section: 12.7
//! title: an is test against a covariant interface follows variance
//! rule: It succeeds when the value's runtime type conforms to the interface (§14.2), or
//!   conforms to an instantiation of it that §12.9 converts to the target.
//! cites: 12.7, 12.9
//! expect: run
//! output: True
//!   True
//!   True
//!   False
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

public class Program
  public static method Main()
    using var k := new Kennel();
    var o: Object := k;
    var p: IProducer<Animal> := k;
    Console.WriteLine(o is IProducer<Dog>);
    Console.WriteLine(o is IProducer<Animal>);
    Console.WriteLine(p is IProducer<Animal>);
    Console.WriteLine(o is not IProducer<Animal>);
  end Main;
end Program;
