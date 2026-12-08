//! case: s22_5_8802
//! doc: spec
//! section: 22.5
//! title: an int default at a parameter typed by a bare type parameter is
//!   rejected at the declaration
//! rule: A default-value expression must be type-compatible with the
//!   parameter's declared type
//! cites: 22.5, 5.1
//! expect: reject
//! diagnostic: default value
//! issue: 8687
//! notes: Harvested from the rev-m14 review (corpus-candidates, c05).
module Conf;
// trace: z: T := 5 needs an implicit conversion from int to the bare type parameter T, which §5.1 provides no row for, so the default is not type-compatible with the declared type and is rejected at the declaration.

public class H
  public static method F<T>(x: T, z: T := 5): T
    return z;
  end F;
  public static method Main()
  end Main;
end H;
