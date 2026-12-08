//! case: s7_5_8806
//! doc: spec
//! section: 7.5
//! title: a null-conditional bound call when the caller type parameter is
//!   named like the interface parameter
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the
//!   access.
//! cites: 14.2, 11.2
//! expect: run
//! stdout: v!
//! issue: 10427
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, f04).
module Conf;
// trace: Caller T=int, interface T=string. c non-null: CS.Get("v") = "v!".

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class CS: IGet<string>
  public method Get(x: string): string
    return x + "!";
  end Get;
end CS;
public class Prog
  public static method F<T, E>(n: T, e: E?): string? where E: IGet<string>
    return e?.Get("v");
  end F;
  public static method Main()
    var c: CS? := new CS();
    Console.WriteLine(F<int, CS>(5, c)!);
  end Main;
end Prog;
