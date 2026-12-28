//! case: s7_6_7801
//! doc: spec
//! section: 7.6
//! title: a null-conditional call of a procedure value has the unit type and draws no warning
//! rule: The result type is nullable (or `()` for procedure-typed values)
//! cites: 7.6, 21.9
//! expect: quiet
//! issue: 11380
module Conf;

public class Door
  public static method Open(h: ((string) -> ())?)
    h?("x");
    var r: () := h?("y");
    Console.WriteLine(r = ());
  end Open;
end Door;
