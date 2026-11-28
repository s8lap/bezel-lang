//! case: s9_7_9907
//! doc: spec
//! section: 9.7
//! title: a generic class method building RG<T> at T = string keeps the string
//! rule: a field is classified by the type its declaration gives it, after substitution at the
//!   instantiation
//! cites: 9.7, 28.9, 14.1
//! expect: run
//! output: 4
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe g09_generic_class_method). RG<T>
//!   at T = string has a string field after substitution; the last call passes "p199" (4
//!   characters) and the stored record is a value copy, so the program prints 4.
module Conf;

public record RG<T>(v: T, k: int);

public class Sink
  public property KeepG: RG<string> := new RG<string>("", 0);
end Sink;

public class Hold<T>
  public constructor() end constructor;
  public method Mk(v: T): RG<T> => new RG<T>(v, 2);
end Hold;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Main(): int
    var i := 0;
    while i < 200 do
      using var h := new Hold<string>();
      K.KeepG := h.Mk("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(K.KeepG.v.Length);
    return 0;
  end Main;
end Program;
