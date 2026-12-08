//! case: s14_2_8816
//! doc: spec
//! section: 14.2
//! title: a bound call result passed to a non-generic string-parameter method
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! stdout: x!
//! issue: 10103
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, g04).
module Conf;
// trace: e.Get("x") has the bound type string; S returns it when non-null: CS.Get("x") = "x!", not null; "x!".

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class CS: IGet<string>
  public method Get(x: string): string
    return x + "!";
  end Get;
end CS;
public class Prog
  public static method S(x: string?): string
    return x ?? "null";
  end S;
  public static method BP<E>(e: E): string where E: IGet<string>
    return S(e.Get("x"));
  end BP;
  public static method Main()
    Console.WriteLine(BP<CS>(new CS()));
  end Main;
end Prog;
