//! case: s22_3_9962
//! doc: spec
//! section: 22.3
//! title: out owned with a name is the one admitted modifier compound on a method parameter
//! rule: The combination `out owned` is the only modifier compound; the others are mutually exclusive.
//! cites: 22.3
//! expect: accept
//! issue: 10086
//! notes: Harvested from the #10086 review (rev-m81). Over-rejection control: the ill-ordered-pair rule must not touch `out owned`.
module Conf;
// trace: `out owned` is the one modifier compound, so the declaration is legal; the body assigns the owned output.

public class Item
  public constructor() end constructor;
end Item;

public class Program
  public static method F(out owned x: Item)
    x := new Item();
  end F;
end Program;
