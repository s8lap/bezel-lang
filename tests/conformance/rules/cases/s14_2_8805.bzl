//! case: s14_2_8805
//! doc: spec
//! section: 14.2
//! title: a bound IPair<string, U> call with a partly concrete bound
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! stdout: s3
//! issue: 10079
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, c01).
module Conf;
// trace: E=PC, U=int, bound IPair<string,int>. PC.First("s",3) = "s"+"3" = "s3". Only First is called.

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
  public static method F<E, U>(e: E, u: U): string where E: IPair<string, U>
    return e.First("s", u);
  end F;
  public static method Main()
    Console.WriteLine(F<PC, int>(new PC(), 3));
  end Main;
end Prog;
