//! case: s27_1_1_0009
//! doc: spec
//! section: 27.1.1
//! title: a lambda parameter annotated with the bound is rejected at a class-bounded type-parameter slot
//! rule: A slot whose type is a type parameter is not such a slot either, whatever its constraints
//! cites: 27.1.1, 27.3
//! expect: reject
//! diagnostic: Animal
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
    return a.Select(lambda(x: Animal) => x.Id()).Sum();
  end Total;

  public static method Main()
    using var d := new Dog();
    var a: Array<Dog> := [d];
    Console.WriteLine(Total(a));
  end Main;
end Program;
