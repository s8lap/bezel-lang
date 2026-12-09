//! case: s17_11_8801
//! doc: spec
//! section: 17.11
//! title: default(T) as a parameter default of a generic method yields the
//!   zero value at T := int
//! rule: `default(T)` produces the zero value of type T.
//! cites: 17.11, 22.5
//! expect: run
//! output: 0
//! issue: 10453
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m24_admit_param_default_t). Admitting twin of s22_5_8803 (a concrete
//!   source at a bare type-parameter target is the rejected shape;
//!   default(T) is the admitted one).
module Conf;
// trace: 22.5 admits default(T) as a default-value expression (it is type T, hence compatible with the parameter z: T). H.F<int>() omits z, so z is default(int), the zero value of int (the quoted sentence), and F returns it. 0 is printed.

public class H
  public static method F<T>(z: T := default(T)): T
    return z;
  end F;
end H;

public class Program
  public static method Main()
    Console.WriteLine(H.F<int>().ToString());
  end Main;
end Program;
