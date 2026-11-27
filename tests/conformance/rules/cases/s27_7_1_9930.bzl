//! case: s27_7_1_9930
//! doc: spec
//! section: 27.7.1
//! title: a static method reference forwarded through a generic identity method equals the original
//! rule: equals every other such reference to `M`
//! cites: 27.7.1, 27.1.1
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9592 / #9593 review (r43-rev-m252-ff1, repro_9592). GenA<T> returns its
//!   argument through a local; the result is a reference to P, as is r, and a reference that captures
//!   no receiver equals every other reference to the same method, so each of the 200 comparisons is
//!   true: 200. Leak-only fix: the corpus has no leak leg, so only the printed total is pinned.
module Conf;

public class Program
  static method P(x: int): int => x + 1;
  static method GenA<T>(f: T): T
    var x := f;
    return x;
  end GenA;

  public static method Main()
    var t := 0;
    var r: (int) -> int := P;
    for var i in 0 ..< 200 do
      if GenA(r) = r then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
