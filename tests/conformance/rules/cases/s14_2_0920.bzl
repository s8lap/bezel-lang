//! case: s14_2_0920
//! doc: spec
//! section: 14.2
//! title: an extension block's constraint is not satisfied through a variance conversion
//! rule: The constraint of a generic extension block (§26.4) is read in the same way.
//! cites: 14.2, 12.9, 26.4
//! expect: reject
//! diagnostic: Count
//! issue: 11264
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

public class Crate<T>
  public Item: T;
  public constructor(item: T)
    Item := item;
  end constructor;
end Crate;

extension Crate<T> where T: IProducer<Animal>
  public method Count(): int => 1;
end extension;

public class Program
  public static method Main()
    using var kennel := new Kennel();
    using var crate := new Crate<Kennel>(kennel);
    Console.WriteLine(crate.Count());
  end Main;
end Program;
