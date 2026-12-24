//! case: s31_2_3_3603
//! doc: spec
//! section: 31.2.3
//! title: an interface arm after an arm that covers it by variance is unreachable
//! rule: A class or an interface that reaches the earlier arm's interface by extension or by
//!   variance (§12.9) is covered in the same way.
//! cites: 31.2.3, 31.2.1, 12.9
//! expect: warn
//! diagnostic: unreachable
//! issue: 10987
module Conf;

public class Animal
end Animal;

public class Dog: Animal
end Dog;

public interface IDetail<out T>
  method Detail(): T?;
end IDetail;

public class DogError: Exception, IDetail<Dog>
  public constructor(m: string)
    base(m);
  end constructor;

  public method Detail(): Dog? => null;
end DogError;

public class Program
  public static method Main()
    try
      throw new DogError("x");
    catch
      IDetail<Animal> => Console.WriteLine("animal detail"),
      IDetail<Dog> => Console.WriteLine("dog detail")
    end;
  end Main;
end Program;
