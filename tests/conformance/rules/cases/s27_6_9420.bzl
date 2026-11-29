//! case: s27_6_9420
//! doc: spec
//! section: 27.6
//! title: a plain assignment through the keyword type path string.Length is rejected
//! rule: Whether the property also has a setter is irrelevant; setter references are not supported.
//! cites: 27.6, 26.5, 22.3
//! expect: reject
//! diagnostic: no static
//! notes: Harvested from the #9811 review (r43-rev-c271b-9811, probe w21). string.Length is an
//!   instance property of string. Through the type name, `T.P` over an instance property is the
//!   27.6 formation of the getter, which is a function value and no storage location, so it
//!   cannot be written, incremented or passed by ref/out. Green on staging (fix #9811).
module Conf;
public class Program
  public static method Main(): int
    string.Length := 1;
    return 0;
  end Main;
end Program;
