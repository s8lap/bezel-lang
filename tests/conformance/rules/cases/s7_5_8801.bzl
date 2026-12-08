//! case: s7_5_8801
//! doc: spec
//! section: 7.5
//! title: a null-conditional bound call reaches an implementation inherited
//!   from a base class
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the
//!   access.
//! cites: 14.2, 11.2
//! expect: run
//! stdout: xb
//! issue: 10427
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, a11).
module Conf;
// trace: d is non-null, so e?.Get("x") performs the call: BaseI.Get("x") = "xb" (string?); the ! yields "xb".

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class BaseI: IGet<string>
  public method Get(x: string): string
    return x + "b";
  end Get;
end BaseI;
public class DerI: BaseI
end DerI;
public class Prog
  public static method DN<E>(e: E?): string? where E: IGet<string>
    return e?.Get("x");
  end DN;
  public static method Main()
    var d: DerI? := new DerI();
    Console.WriteLine(DN<DerI>(d)!);
  end Main;
end Prog;
