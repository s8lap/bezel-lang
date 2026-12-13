//! case: l2_8_9703
//! doc: stdlib
//! section: 2.8
//! title: a bound long's CompareTo returns a negative number when it is the smaller operand
//! rule: `a.CompareTo(b)` returns a negative number if `a < b`, zero if equal, a positive number if
//!   `a > b`.
//! cites: 2.8, 14.2
//! expect: run
//! stdout: neg
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe N4_bound_long_compare).
module Conf;
// trace: The bound `where T: IComparable<T>` gives T the surface of IComparable's members (14.2), so `e.CompareTo(o)` is the interface's own method (2.8). `long` conforms to `IComparable<long>`, so the instantiation is admitted. `a.CompareTo(b)` returns a negative number if `a < b` (2.8); 1L is the smaller operand, so the result is negative and the sign test yields `neg`. The stdlib fixes the sign only, so the case observes the sign and not the magnitude.
public class Prog
  static method Sig(c: int): string
    return (if c < 0 then "neg" elif c = 0 then "eq" else "pos");
  end Sig;
  static method D<T>(e: T, o: T): int where T: IComparable<T>
    return e.CompareTo(o);
  end D;
  public static method Main()
    Console.WriteLine(Sig(D<long>(1L, 2L)));
  end Main;
end Prog;
