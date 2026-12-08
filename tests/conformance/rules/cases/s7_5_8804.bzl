//! case: s7_5_8804
//! doc: spec
//! section: 7.5
//! title: a null-conditional call of a bound-interface method returning the
//!   interface parameter type
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the
//!   access.
//! cites: 14.2, 11.2
//! expect: run
//! stdout: ak
//! issue: 10427
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, d11).
module Conf;
// trace: IPick<string>.Keep<S>(x: string, s: S): string (interface T = string). c non-null: CK.Keep("a", 7) = "a"+"k" = "ak".

public interface IPick<T>
  method Pick<S>(x: T, s: S): S;
  method Keep<S>(x: T, s: S): T;
end IPick;
public class CK: IPick<string>
  public method Pick<S>(x: string, s: S): S
    return s;
  end Pick;
  public method Keep<S>(x: string, s: S): string
    return x + "k";
  end Keep;
end CK;
public class Prog
  public static method F<T, E>(t: T, e: E?): string? where E: IPick<string>
    return e?.Keep<T>("a", t);
  end F;
  public static method Main()
    var c: CK? := new CK();
    Console.WriteLine(F<int, CK>(7, c)!);
  end Main;
end Prog;
