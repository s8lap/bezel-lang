//! case: s7_5_8803
//! doc: spec
//! section: 7.5
//! title: a null-conditional call of a generic bound-interface method at the
//!   caller type parameter
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the
//!   access.
//! cites: 14.2, 11.2
//! expect: run
//! stdout: 7
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, d09).
module Conf;
// trace: c is non-null so the call runs: CK.Pick at S=int returns s = 7 (int?); ! gives 7; ToString "7".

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
  public static method F<T, E>(t: T, e: E?): T? where E: IPick<string>
    return e?.Pick<T>("a", t);
  end F;
  public static method Main()
    var c: CK? := new CK();
    Console.WriteLine(F<int, CK>(7, c)!.ToString());
  end Main;
end Prog;
