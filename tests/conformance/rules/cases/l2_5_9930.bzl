//! case: l2_5_9930
//! doc: stdlib
//! section: 2.5
//! title: a compound assignment to the read-only Ticks of a TimeSpan is rejected
//! rule: public readonly property Ticks: long;
//! cites: 2.5, 23.3, 17.6
//! expect: reject
//! diagnostic: read-only property
//! notes: Harvested from the #9480 review (r43-rev-m214-9480, p_reject_more; the probe's new
//!   TimeSpan(1) is replaced by TimeSpan.FromTicks, since the closed constructor surface of 17.7
//!   rejects it). TimeSpan declares Ticks as a readonly property, so += writes a property with no
//!   setter. Accepting twin: l4_4_9931.
module Conf;

public class Program
  public static method Main()
    var t := TimeSpan.FromTicks(5);
    t.Ticks += 1;
  end Main;
end Program;
