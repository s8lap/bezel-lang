//! case: s12_1_0091
//! doc: spec
//! section: 12.1
//! title: a plain `set` does not override `set(owned)`
//! rule: Each accessor has the visibility of the one it overrides (§13.6), and `set(owned)`
//!   overrides `set(owned)` only (§23.3).
//! cites: 12.1, 23.3
//! expect: reject
//! diagnostic: owned
//! issue: 11266
module Conf;

public class Item
end Item;

public class Slot
  protected owned _item: Item := new Item();

  public virtual property Held: Item
    get => _item;
    set(owned) => _item := value;
  end Held;
end Slot;

public class Ignoring: Slot
  public override property Held: Item
    get => _item;
    set => do
    end;
  end Held;
end Ignoring;

public class Program
  public static method Main()
    using var s := new Ignoring();
    s.Held := new Item();
  end Main;
end Program;
