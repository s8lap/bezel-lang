//! case: l4_4_9930
//! doc: stdlib
//! section: 4.4
//! title: assigning the read-only Count of an Array is rejected, compound and increment forms alike
//! rule: public pure readonly property Count: int;
//! cites: 4.4, 23.3, 17.6
//! expect: reject
//! diagnostic: read-only property
//! notes: Harvested from the #9480 review (r43-rev-m214-9480, p_reject_more and p_fs). Array<T>
//!   declares Count as a readonly property, so the compound assignment is a write to a property that
//!   has no setter. Nothing else in the file is wrong; accepting twin: l4_4_9931, a user class whose
//!   own Count is settable.
module Conf;

public class Program
  public static method Main()
    var a := new Array<int>();
    a.Count += 1;
  end Main;
end Program;
