//! case: s14_2_0921
//! doc: spec
//! section: 14.2
//! title: an interface satisfies a constraint that names it
//! rule: T is I itself, or an interface that has I in its extension chain
//! cites: 14.2, 12.9
//! expect: run
//! output: 1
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
    var animals: IProducer<Animal> := kennel;
    Console.WriteLine(Uses.Bounded(animals));
  end Main;
end Program;
