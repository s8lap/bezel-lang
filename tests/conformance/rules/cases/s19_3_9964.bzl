//! case: s19_3_9964
//! doc: spec
//! section: 19.3
//! title: a type pattern against an interface follows variance
//! rule: an interface pattern matches where `is` would succeed, variance included (§12.7)
//! cites: 19.3, 12.7, 12.9
//! expect: run
//! output: producer of animals
//!   sink of dogs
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
    Console.WriteLine((case o of
      IProducer<Animal> => "producer of animals",
      _ => "other"));
    Console.WriteLine((case o of
      ISink<Object> => "sink of objects",
      ISink<Dog> => "sink of dogs",
      _ => "other"));
  end Main;
end Program;
