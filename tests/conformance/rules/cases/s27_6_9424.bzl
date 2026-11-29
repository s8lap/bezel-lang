//! case: s27_6_9424
//! doc: spec
//! section: 27.6
//! title: a ref argument naming the type path StringBuilder.Length in a constructor call is rejected
//! rule: Whether the property also has a setter is irrelevant; setter references are not supported.
//! cites: 27.6, 26.5, 22.3
//! expect: reject
//! diagnostic: no static
//! notes: Harvested from the #9811 review (r43-rev-c271b-9811, probe w36). StringBuilder.Length is an
//!   instance property of StringBuilder. Through the type name, `T.P` over an instance property
//!   is the 27.6 formation of the getter, which is a function value and no storage location, so
//!   it cannot be written, incremented or passed by ref/out. Green on staging (fix #9811).
module Conf;
public class H
  public constructor(ref x: int)
    x := 1;
  end constructor;
end H;
public class Program
  public static method Main(): int
    var h := new H(ref StringBuilder.Length);
    return 0;
  end Main;
end Program;
