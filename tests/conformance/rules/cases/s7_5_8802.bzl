//! case: s7_5_8802
//! doc: spec
//! section: 7.5
//! title: a null-conditional bound call at a generic class that lists the
//!   interface with permuted arguments
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the
//!   access.
//! cites: 14.2, 14.1
//! expect: run
//! stdout: 9
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, c05).
module Conf;
// trace: g is non-null, so the call runs: PG<int,string>.Second(a: string, b: int) returns b = 9 (int?); ! yields 9.

public interface IPair<A, B>
  method First(a: A, b: B): A;
  method Second(a: A, b: B): B;
end IPair;
public class PC: IPair<string, int>
  public method First(a: string, b: int): string
    return a + b.ToString();
  end First;
  public method Second(a: string, b: int): int
    return b * 2;
  end Second;
end PC;
public class PG<X, Y>: IPair<Y, X>
  public method First(a: Y, b: X): Y
    return a;
  end First;
  public method Second(a: Y, b: X): X
    return b;
  end Second;
end PG;
public class Prog
  public static method F<E>(e: E?): int? where E: IPair<string, int>
    return e?.Second("p", 9);
  end F;
  public static method Main()
    var g: PG<int, string>? := new PG<int, string>();
    Console.WriteLine(F<PG<int, string>>(g)!);
  end Main;
end Prog;
