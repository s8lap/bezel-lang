//! case: s14_2_0918
//! doc: spec
//! section: 14.2
//! title: a class does not satisfy an interface constraint through a variance conversion
//! rule: So a class that lists `IProducer<Dog>` does not satisfy `where T: IProducer<Animal>`,
//!   and `IProducer<Dog>` itself does not either.
//! cites: 14.2, 12.9
//! expect: reject
//! diagnostic: constraint
module Conf;

public class Animal
end Animal;

public class Dog: Animal
end Dog;

public interface IProducer<out T>
  method Make(): T;
end IProducer;

public class Kennel: IProducer<Dog>
  private owned readonly _dog: Dog := new Dog();
  public method Make(): Dog => _dog;
end Kennel;

public static class Uses
  public static method Bounded<T>(x: T): int where T: IProducer<Animal> => 1;
end Uses;

public class Program
  public static method Main()
    using var kennel := new Kennel();
    Console.WriteLine(Uses.Bounded(kennel));
  end Main;
end Program;
