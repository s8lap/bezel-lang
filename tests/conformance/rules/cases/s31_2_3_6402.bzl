//! case: s31_2_3_6402
//! doc: spec
//! section: 31.2.3
//! title: an interface arm naming the nullable form of the type argument covers a later arm
//! rule: An arm is unreachable when an earlier, unguarded arm already matches every
//!   exception it could match — each type the later arm names being the earlier
//!   arm's type, a class deriving from it, or a class implementing an
//!   interface type the earlier arm names …
//! cites: 31.2.3, 12.9, 5.1
//! expect: warn
//! diagnostic: unreachable
//! issue: 10987
//! notes: §12.9 decides the cover: "under `out`, `I<S>` converts to `I<T>` when `S` so
//!   converts to `T`", and it names `Dog` to `Animal?`.
//!   Harvested from the rv-10987 review's harvest list, program H13, trimmed to
//!   the interface and the exception class it uses. IDetail is covariant, and the
//!   class implements IDetail<Dog>; the earlier arm names IDetail<Animal?>, and
//!   Dog reaches Animal? (Dog to Animal by the class-to-base conversion, then
//!   Animal to Animal? by the nullable conversion), so the class reaches the
//!   earlier arm's interface by variance and the DogError arm behind it is
//!   unreachable.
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
      IDetail<Animal?> => do s := s + "0"; end,
      DogError => do s := s + "1"; end
    end;
    Console.WriteLine(s);
  end Main;
end Program;
