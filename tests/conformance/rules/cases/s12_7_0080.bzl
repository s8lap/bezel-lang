//! case: s12_7_0080
//! doc: spec
//! section: 12.7
//! title: as to a variant instantiation yields the value, and its members are called through it
//! rule: It succeeds when the value's runtime type conforms to the interface (§14.2), or
//!   conforms to an instantiation of it that §12.9 converts to the target.
//! cites: 12.7, 12.9, 17.4
//! expect: run
//! output: 5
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
    using var d := new Dog();
    var o: Object := k;
    var s := o as ISink<Dog>;
    if s is not null then
      Console.WriteLine(s.Put(d));
    end;
  end Main;
end Program;
