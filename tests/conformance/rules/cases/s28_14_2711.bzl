//! case: s28_14_2711
//! doc: spec
//! section: 28.14
//! title: an owned-return instance method stores no class-typed scoped parameter
//! rule: an instance method whose return is `owned` stores such a parameter neither directly nor through a forward
//! cites: 28.14
//! expect: reject
//! diagnostic: callee's bound
//! issue: 9275
module Conf;

public class Token
  public constructor()
  end constructor;
end Token;

public class Item
  public V: int := 0;
end Item;

public class Holder
  private _src: Item?;
  public method Hold(scoped src: Item): owned Token
    _src := src;
    return new Token();
  end Hold;
end Holder;
