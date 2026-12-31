//! case: s29_2_7986
//! doc: spec
//! section: 29.2
//! title: a literal source of two sibling classes has no common type
//! rule: and there is no search for a common base class
//! cites: 29.2, 20
//! expect: reject
//! diagnostic: type
//! issue: 11636
module Conf;

public class Animal
  public N: int := 1;
end Animal;

public class Dog: Animal
end Dog;

public class Cat: Animal
end Cat;

public class Program
  public static method Main()
    using var d := new Dog();
    using var k := new Cat();
    for var x in [d, k] do
      Console.WriteLine(x.N);
    end;
  end Main;
end Program;
