//! case: s22_3_9965
//! doc: spec
//! section: 22.3
//! title: a single ref modifier with a name stays admitted on a lambda parameter
//! rule: The combination `out owned` is the only modifier compound; the others are mutually exclusive.
//! cites: 22.3
//! expect: accept
//! issue: 10086
//! notes: Harvested from the #10086 review (rev-m81). The admitting twin of the lambda `ref owned` case.
module Conf;
// trace: `ref` alone is one modifier, so the lambda parameter is legal.

public class Item
  public constructor() end constructor;
end Item;

public class Program
  public method F(): int
    var g := lambda(ref x: Item) => 1;
    return 1;
  end F;
end Program;
