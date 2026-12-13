//! case: l2_8_9702
//! doc: stdlib
//! section: 2.8
//! title: a bound int's CompareTo returns a negative, zero or positive number by the operands' order
//! rule: `a.CompareTo(b)` returns a negative number if `a < b`, zero if equal, a positive number if
//!   `a > b`.
//! cites: 2.8, 14.2
//! expect: run
//! output: neg
//!   pos
//!   eq
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe N3_bound_int_compare).
module Conf;
// trace: The bound `where T: IComparable<T>` gives T the surface of IComparable's members (14.2), so `e.CompareTo(o)` is the interface's own method (2.8). `int` conforms to `IComparable<int>`, so each instantiation is admitted. `a.CompareTo(b)` returns a negative number if `a < b`, zero if equal, a positive number if `a > b` (2.8): 1 < 2 gives `neg`, 2 > 1 gives `pos`, and 1 = 1 gives `eq`. The stdlib fixes the sign only, so the case observes the sign and not the magnitude.
public class Prog
  static method Sig(c: int): string
    return (if c < 0 then "neg" elif c = 0 then "eq" else "pos");
  end Sig;
  static method D<T>(e: T, o: T): int where T: IComparable<T>
    return e.CompareTo(o);
  end D;
  public static method Main()
    Console.WriteLine(Sig(D<int>(1, 2)));
    Console.WriteLine(Sig(D<int>(2, 1)));
    Console.WriteLine(Sig(D<int>(1, 1)));
  end Main;
end Prog;
