//! case: s14_2_8810
//! doc: spec
//! section: 14.2
//! title: a generic method of the bound interface called at the caller type
//!   parameter
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! stdout: 7
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, d08).
module Conf;
// trace: E=CK, T=int. IPick<string>.Pick<S>(x: string, s: S): S at S=int; CK.Pick returns s = 7. ToString "7".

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
  public static method F<T, E>(t: T, e: E): T where E: IPick<string>
    return e.Pick<T>("a", t);
  end F;
  public static method Main()
    Console.WriteLine(F<int, CK>(7, new CK()).ToString());
  end Main;
end Prog;
