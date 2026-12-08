//! case: s14_2_8815
//! doc: spec
//! section: 14.2
//! title: a bound call when the interface parameter name equals a caller type
//!   parameter name
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! stdout: va
//! issue: 10079
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, f01).
module Conf;
// trace: Caller A=int; the interface own parameter A is string. CA.Get("v") = "va".

public interface IGetA<A>
  method Get(x: A): A;
end IGetA;
public class CA: IGetA<string>
  public method Get(x: string): string
    return x + "a";
  end Get;
end CA;
public class Prog
  public static method F<A, E>(n: A, e: E): string where E: IGetA<string>
    return e.Get("v");
  end F;
  public static method Main()
    Console.WriteLine(F<int, CA>(5, new CA()));
  end Main;
end Prog;
