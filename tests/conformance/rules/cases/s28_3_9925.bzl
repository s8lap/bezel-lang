//! case: s28_3_9925
//! doc: spec
//! section: 28.3
//! title: discarded record constructions inside a lambda body run cleanly, the closure result exact,
//!   200x
//! rule: is reclaimed automatically once the expression that produced it is finished with it
//! cites: 28.3.11, 21.9, 27.5
//! expect: run
//! stdout: 19900
//! notes: Harvested from the #9517 review (r43-rev-m213-9517, probe g_lambda). The lambda body discards
//!   a record construction in both the bare and the _ := spelling, then returns k. Each call returns
//!   its argument, so the sum over 0 to 199 is 19900.
module Conf;

public record N(s: string, n: int);

public class Program
  public static method Main()
    var f := lambda(k: int) => do
      new N("p" + k.ToString(), 1);
      _ := new N("p" + k.ToString(), 1);
      return k;
    end;
    var i := 0;
    var t := 0;
    while i < 200 do
      t := t + f(i);
      i := i + 1;
    end while;
    Console.WriteLine(t);
  end Main;
end Program;
