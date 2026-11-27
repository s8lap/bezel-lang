//! case: l2_5_9931
//! doc: stdlib
//! section: 2.5
//! title: assigning the read-only Year of a DateTime value is rejected
//! rule: public readonly property Year: int;
//! cites: 2.5, 23.3, 17.6
//! expect: reject
//! diagnostic: read-only property
//! notes: Harvested from the #9480 review (r43-rev-m214-9480, p_imp and p_shadow_inst). DateTime
//!   declares Year as a readonly property, so the assignment writes a property with no setter even
//!   though the receiver is a local variable. Accepting twin: l4_4_9931 (a user class's own Year is
//!   settable).
module Conf;

public class Program
  public static method Main()
    var d := DateTime.UtcNow;
    d.Year := 2000;
  end Main;
end Program;
