//! case: s7_5_8805
//! doc: spec
//! section: 7.5
//! title: a null-conditional bound call at a null receiver yields null
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the
//!   access.
//! cites: 14.2, 7.1
//! expect: run
//! stdout: True
//! issue: 10427
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, e08).
module Conf;
// trace: c is null, so e?.Get("n") performs no access and is null; null = null is true; bool renders True (8.5).

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class CS: IGet<string>
  public method Get(x: string): string
    return x + "!";
  end Get;
end CS;
public class Prog
  public static method F<E>(e: E?): string? where E: IGet<string>
    return e?.Get("n");
  end F;
  public static method Main()
    var c: CS? := null;
    Console.WriteLine(F<CS>(c) = null);
  end Main;
end Prog;
