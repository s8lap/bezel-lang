//! case: s14_2_8806
//! doc: spec
//! section: 14.2
//! title: a bound call whose interface parameter names are permuted against
//!   the caller type parameters
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! stdout: 6
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, c03).
module Conf;
// trace: F<PC,int,string>: B=int, A=string, bound IPair<string,int>; PC conforms. e.Second("s",3) = PC.Second = 3*2 = 6.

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
  public static method F<E, B, A>(e: E, b: B, a: A): B where E: IPair<A, B>
    return e.Second(a, b);
  end F;
  public static method Main()
    Console.WriteLine(F<PC, int, string>(new PC(), 3, "s"));
  end Main;
end Prog;
