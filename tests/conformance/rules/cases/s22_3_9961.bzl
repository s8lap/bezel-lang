//! case: s22_3_9961
//! doc: spec
//! section: 22.3
//! title: owned ref is not a legal modifier compound on a method parameter
//! rule: The combination `out owned` is the only modifier compound; the others are mutually exclusive.
//! cites: 22.3
//! expect: reject
//! diagnostic: modifier
//! issue: 10086
//! notes: Harvested from the #10086 review (rev-m81).
module Conf;
// trace: `owned ref` is a compound other than `out owned`, so it is rejected whichever order the two words come in.

public class Item
  public constructor() end constructor;
end Item;

public class Program
  public method F(owned ref x: Item)
  end F;
end Program;
