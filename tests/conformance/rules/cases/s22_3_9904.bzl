//! case: s22_3_9904
//! doc: spec
//! section: 22.3
//! title: a method parameter named `scoped` is an ordinary identifier
//! rule: `scoped` — storage-bounded retention
//! cites: 22.3, 1.4
//! expect: accept
//! issue: 10133
//! notes: Harvested from rev-m90 (#10133) (h14). 
module Conf;
// trace: B.2: scoped has keyword meaning only where it is the modifier (a name follows it); here a colon follows, so it is an ordinary identifier naming the parameter.

public class Program
  public method F(scoped: int)
  end F;
end Program;
