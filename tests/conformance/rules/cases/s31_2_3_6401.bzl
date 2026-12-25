//! case: s31_2_3_6401
//! doc: spec
//! section: 31.2.3
//! title: a guarded earlier arm covers nothing, so the later arm is reached
//! rule: A guarded earlier arm covers nothing — its guard may decline, leaving the
//!   later arm reachable — while a guard on the later arm does not rescue it,
//!   the guard never being reached.
//! cites: 31.2.3, 31.2.1, 19.4
//! expect: run
//! output: 1
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program H14, trimmed to
//!   the interface and the exception class it uses. The first arm names
//!   IDetail<Animal> but carries a guard, and a guarded earlier arm covers
//!   nothing: its guard may decline, so the DogError arm behind it stays
//!   reachable. The guard reads the empty string s, so 0 > 5 is false and the
//!   guard declines at run time, which selects the DogError arm and prints 1.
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
    var s: string := "";
    try
      throw new DogError("x");
    catch
      IDetail<Animal> when s.Length > 5 => do s := s + "0"; end,
      DogError => do s := s + "1"; end
    end;
    Console.WriteLine(s);
  end Main;
end Program;
