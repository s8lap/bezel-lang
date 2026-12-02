//! case: s22_3_9960
//! doc: spec
//! section: 22.3
//! title: ref owned is not a legal modifier compound on a method parameter
//! rule: The combination `out owned` is the only modifier compound; the others are mutually exclusive.
//! cites: 22.3
//! expect: reject
//! diagnostic: modifier
//! issue: 10086
//! notes: Harvested from the #10086 review (rev-m81). Pair with the single-modifier twin below.
module Conf;
// trace: `ref owned` is a compound other than `out owned`, so the parameter declaration is rejected.

public class Item
  public constructor() end constructor;
end Item;

public class Program
  public method F(ref owned x: Item)
  end F;
end Program;
