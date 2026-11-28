//! case: s9_7_9904
//! doc: spec
//! section: 9.7
//! title: a generic method with an inferred T = string keeps the string it was given
//! rule: a field is classified by the type its declaration gives it, after substitution at the
//!   instantiation
//! cites: 9.7, 28.9, 14.1
//! expect: run
//! output: 690
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe g17_inferred_T). Put("p" +
//!   i.ToString()) infers T = string; the loop adds x.v.Length = 1 + digits(i) for i = 0..199:
//!   490 + 200 = 690.
module Conf;

public record RG<T>(v: T, k: int);

public class Program
  public static method Put<T>(v: T): RG<T> => new RG<T>(v, 2);

  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 200 do
      var x := Put("p" + i.ToString());
      t := t + x.v.Length;
      i := i + 1;
    end;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
