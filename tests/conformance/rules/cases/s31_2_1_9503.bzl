//! case: s31_2_1_9503
//! doc: spec
//! section: 31.2.1
//! title: an interface arm takes an exception that converts to the interface by variance
//! rule: the arm takes exactly the throwables for which an `is` test against that interface
//!   succeeds, variance included (§12.7)
//! cites: 31.2.1, 12.7, 12.9
//! expect: run
//! output: animal detail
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
      Exception => Console.WriteLine("other")
    end;
  end Main;
end Program;
