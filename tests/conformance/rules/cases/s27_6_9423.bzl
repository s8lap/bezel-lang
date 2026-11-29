//! case: s27_6_9423
//! doc: spec
//! section: 27.6
//! title: an out argument naming the type path StringBuilder.Length is rejected
//! rule: Whether the property also has a setter is irrelevant; setter references are not supported.
//! cites: 27.6, 26.5, 22.3
//! expect: reject
//! diagnostic: no static
//! notes: Harvested from the #9811 review (r43-rev-c271b-9811, probe w30). StringBuilder.Length is an
//!   instance property of StringBuilder. Through the type name, `T.P` over an instance property
//!   is the 27.6 formation of the getter, which is a function value and no storage location, so
//!   it cannot be written, incremented or passed by ref/out. Green on staging (fix #9811).
module Conf;
public class Program
  public static method Main(): int
    var ok := int.TryParse("5", out StringBuilder.Length);
    Console.WriteLine(ok);
    return 0;
  end Main;
end Program;
