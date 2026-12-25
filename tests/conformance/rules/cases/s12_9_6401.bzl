//! case: s12_9_6401
//! doc: spec
//! section: 12.9
//! title: an invariant interface arm does not cover a later class arm
//! rule: Type parameters without `out` or `in` are invariant.
//! cites: 12.9, 31.2.3, 31.2.1
//! expect: run
//! output: 1
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program H11, trimmed to
//!   the interface and the exception class it uses. IFix declares no marker, so
//!   its type parameter is invariant: the class implements IFix<Dog> and not
//!   IFix<Animal>, and the two instantiations are unrelated types. The earlier arm
//!   names IFix<Animal>, which matches no throwable the program throws, so it
//!   covers nothing and the DogError arm behind it stays reachable, printing 1.
module Conf;

public class Animal
end Animal;

public class Dog: Animal
end Dog;

public interface IFix<T>
end IFix;

public class DogError: Exception, IFix<Dog>
  public constructor(m: string)
    base(m);
  end constructor;
end DogError;

public class Program
  public static method Main()
    var s: string := "";
    try
      throw new DogError("x");
    catch
      IFix<Animal> => do s := s + "0"; end,
      DogError => do s := s + "1"; end
    end;
    Console.WriteLine(s);
  end Main;
end Program;
