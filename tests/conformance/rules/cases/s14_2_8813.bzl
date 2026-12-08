//! case: s14_2_8813
//! doc: spec
//! section: 14.2
//! title: a bound call through a null-forgiving nullable receiver
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 7.4
//! expect: run
//! stdout: b!
//! issue: 10079
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, e03).
module Conf;
// trace: c is non-null; e! yields the E value; CS.Get("b") = "b!".

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class CS: IGet<string>
  public method Get(x: string): string
    return x + "!";
  end Get;
end CS;
public class Prog
  public static method F<E>(e: E?): string where E: IGet<string>
    return e!.Get("b");
  end F;
  public static method Main()
    var c: CS? := new CS();
    Console.WriteLine(F<CS>(c));
  end Main;
end Prog;
