//! case: l2_2_9987
//! doc: stdlib
//! section: 2.2
//! title: Math.Max and Math.Clamp over a choice in a generic method use its CompareTo
//! rule: public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//! cites: 2.2, 14.2, 35.8
//! expect: run
//! output: 3\n1
//! issue: 10990
//! notes: Trace: Ch lists IComparable<Ch>, so Q = Ch satisfies the bound. Max of B(1) and A(3) has N 3; Clamp(A(3), B(1), B(1)) has N 1.
module Conf;
import System;
import System.Collections.Generic;

public interface IHasK
  method K(): int;
end IHasK;
public class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
  public static method Hi<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Max(a, b);
  public static method Cl<Q>(v: Q, a: Q, b: Q): Q where Q: IComparable<Q> => Math.Clamp(v, a, b);
end G;
public choice Ch: IComparable<Ch>
  A(n: int),
  B(n: int);
  public method N(): int => (case this of A(var n) => n, B(var n) => n);
  public method CompareTo(other: Ch): int => this.N() - other.N();
end Ch;
public class Program
  public static method Main(): int
    var a := Ch.A(3); var b := Ch.B(1);
    Console.WriteLine(G.Hi(b, a).N().ToString());
    Console.WriteLine(G.Cl(a, b, b).N().ToString());
    return 0;
  end Main;
end Program;
