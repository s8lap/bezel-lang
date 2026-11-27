//! case: s27_7_1_9931
//! doc: spec
//! section: 27.7.1
//! title: a static method reference forwarded through a generic nullable-returning method equals the
//!   original
//! rule: equals every other such reference to `M`
//! cites: 27.7.1, 7.2, 8.4
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9592 / #9593 review (r43-rev-m252-ff1, repro_9593). GenN<T> returns its
//!   argument as a T?; the result is present (7.2) and a present operand reaches the function-value
//!   equality (8.4), which holds between two references to the static method P: 200. Leak-only fix:
//!   only the printed total is pinned.
module Conf;

public class Program
  static method P(x: int): int => x + 1;
  static method GenN<T>(f: T): T? => f;

  public static method Main()
    var t := 0;
    var r: (int) -> int := P;
    for var i in 0 ..< 200 do
      if GenN(r) = r then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
