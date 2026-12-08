//! case: s14_2_8811
//! doc: spec
//! section: 14.2
//! title: a generic bound-interface method at a caller type parameter unlike
//!   the interface argument
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! stdout: w
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, d12).
module Conf;
// trace: E=CKI, T=string; bound IPickI<int>. Pick<string>(1, "w") returns s = "w".

public interface IPickI<T>
  method Pick<S>(x: T, s: S): S;
end IPickI;
public class CKI: IPickI<int>
  public method Pick<S>(x: int, s: S): S
    return s;
  end Pick;
end CKI;
public class Prog
  public static method F<T, E>(t: T, e: E): T where E: IPickI<int>
    return e.Pick<T>(1, t);
  end F;
  public static method Main()
    Console.WriteLine(F<string, CKI>("w", new CKI()));
  end Main;
end Prog;
