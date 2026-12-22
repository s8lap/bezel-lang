//! case: s27_1_1_0010
//! doc: spec
//! section: 27.1.1
//! title: an unannotated lambda reaches the bound's members at a type-parameter slot
//! rule: a lambda written there annotates the parameter `T` or leaves the annotation off, and reaches `Animal`'s members through the bound
//! cites: 27.1.1, 27.4
//! expect: run
//! stdout: 14
//! issue: 10650
module Conf;

public class Animal
  public virtual method Id(): int => 4;
end Animal;

public class Dog: Animal
  public override method Id(): int => 7;
end Dog;

public class Program
  static method Total<T>(a: Array<T>): int where T: Animal
    return a.Select(lambda(x) => x.Id()).Sum() + a.Select(lambda(x: T) => x.Id()).Sum();
  end Total;

  public static method Main()
    using var d := new Dog();
    var a: Array<Dog> := [d];
    Console.WriteLine(Total(a));
  end Main;
end Program;
