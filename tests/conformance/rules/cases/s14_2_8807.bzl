//! case: s14_2_8807
//! doc: spec
//! section: 14.2
//! title: a bound call at a generic class that lists the interface with
//!   permuted arguments
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 14.1
//! expect: run
//! stdout: p9
//! issue: 10079
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, c04).
module Conf;
// trace: PG<int,string> lists IPair<Y,X> with X=int, Y=string, i.e. IPair<string,int>, so it satisfies the bound. PG.First(a: Y, b: X) returns a = "p"; PG.Second(a: Y, b: X) returns b = 9, ToString "9". Result "p9".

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
  public static method F<E>(e: E): string where E: IPair<string, int>
    return e.First("p", 9) + e.Second("p", 9).ToString();
  end F;
  public static method Main()
    Console.WriteLine(F<PG<int, string>>(new PG<int, string>()));
  end Main;
end Prog;
