//! case: s9_7_9910
//! doc: spec
//! section: 9.7
//! title: a generic method instantiated only at int is unaffected and keeps its value
//! rule: a field is classified by the type its declaration gives it, after substitution at the
//!   instantiation
//! cites: 9.7, 14.1
//! expect: run
//! output: 19900
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe g05_T_int_only). The sum of i
//!   for i = 0..199 is 199*200/2 = 19900; an int field holds no reference, so the instantiation
//!   is a control for the string instantiations above.
module Conf;

public record RG<T>(v: T, k: int);

public class Program
  public static method Put<T>(v: T): RG<T> => new RG<T>(v, 2);

  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 200 do
      var a := Put<int>(i);
      t := t + a.v;
      i := i + 1;
    end;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
