//! case: s22_3_9002
//! doc: spec
//! section: 22.3
//! title: an out call of a function field read through a class-bound type parameter is admitted
//! rule: The argument's static type must be exactly the parameter's referent type.
//! cites: 22.3, 14.2
//! expect: run
//! output: 5
//! notes: Harvested from the rv-9984 review (probe j07).
module Conf;
public class Bo<T>
  public F: ((out T) -> ())? := null;
end Bo;
public class Program
  static method Ou(out x: int)
    x := 5;
  end Ou;
  static method Use<U>(b: U): int where U: Bo<int>
    var a := 7;
    b.F!(out a);
    return a;
  end Use;
  public static method Main(): int
    using var b := new Bo<int>();
    b.F := Ou;
    Console.WriteLine(Use<Bo<int>>(b));
    return 0;
  end Main;
end Program;
