//! case: l2_4_9930
//! doc: stdlib
//! section: 2.4
//! title: assigning the static read-only property Environment.NewLine is rejected
//! rule: public static readonly property NewLine: string;
//! cites: 2.4, 23.3, 17.6
//! expect: reject
//! diagnostic: read-only property
//! notes: Harvested from the #9480 review (r43-rev-m214-9480, p_reject_more). Environment.NewLine is a
//!   static readonly property, so assigning it is a write to a property with no setter. Nothing else in
//!   the file is wrong; accepting twin: l4_4_9931 for user-declared settable properties.
module Conf;

public class Program
  public static method Main()
    Environment.NewLine := "x";
  end Main;
end Program;
