//! case: s22_3_9964
//! doc: spec
//! section: 22.3
//! title: ref owned is not a legal modifier compound on a lambda parameter
//! rule: The combination `out owned` is the only modifier compound; the others are mutually exclusive.
//! cites: 22.3
//! expect: reject
//! diagnostic: modifier
//! issue: 10086
//! notes: Harvested from the #10086 review (rev-m81).
module Conf;
// trace: the lambda parameter takes the same modifier set; `ref owned` is not `out owned`, so it is rejected.

public class Item
  public constructor() end constructor;
end Item;

public class Program
  public method F(): int
    var g := lambda(ref owned x: Item) => 1;
    return 1;
  end F;
end Program;
