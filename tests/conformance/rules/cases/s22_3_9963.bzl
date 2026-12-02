//! case: s22_3_9963
//! doc: spec
//! section: 22.3
//! title: a single owned modifier with a name stays admitted on a method parameter
//! rule: The combination `out owned` is the only modifier compound; the others are mutually exclusive.
//! cites: 22.3
//! expect: accept
//! issue: 10086
//! notes: Harvested from the #10086 review (rev-m81). The review's candidate used an int parameter; a class-typed one avoids a second ground about owned on a value type.
module Conf;
// trace: `owned` alone is one modifier, not a compound; the declaration is legal.

public class Item
  public constructor() end constructor;
end Item;

public class Program
  public method F(owned x: Item)
  end F;
end Program;
