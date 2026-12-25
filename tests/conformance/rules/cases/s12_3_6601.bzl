//! case: s12_3_6601
//! doc: spec
//! section: 12.3
//! title: base.Q reaches the base class's property, not the override's
//! rule: Inside a derived member, `base.Name(...)` calls the base
//!   class's implementation, bypassing virtual dispatch. `base.P`
//!   and `base[i]` reach the base class's property and indexer in
//!   the same way: a read runs the base `get`, and an assignment
//!   runs the base `set`.
//! cites: 12.3
//! expect: run
//! stdout: ef
module Conf;
// trace: base.Q bypasses the virtual dispatch and calls the base class's implementation, so the read runs the base's get and yields the base's own ["e","f"].

public class Vw
  protected _q: [2]string := ["e", "f"];
  public virtual property Q: [2]string
    get => _q;
    set => _q := value;
  end Q;
end Vw;

public class Va: Vw
  public override property Q: [2]string := ["a", "b"];
  public method G(): [2]string => base.Q;
end Va;

public class Program
  public static method Main()
    using var c := new Va();
    var v := c.G();
    Console.WriteLine($"{v[0]}{v[1]}");
  end Main;
end Program;
