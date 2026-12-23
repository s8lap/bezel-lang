//! case: s12_1_0082
//! doc: spec
//! section: 12.1
//! title: an override that declares only the setter of a read-write property is rejected
//! rule: An override of a property or an indexer declares the accessors of the overridden
//!   member, and no others: `get` where the overridden member has a `get`, and `set` where it
//!   has a `set`.
//! cites: 12.1
//! expect: reject
//! diagnostic: accessor
//! issue: 11266
module Conf;

public class Meter
  protected _value: int := 5;

  public virtual property Value: int
    get => _value;
    set => _value := value;
  end Value;
end Meter;

public class WriteOnly: Meter
  public override property Value: int
    set => _value := value;
  end Value;
end WriteOnly;

public class Program
  public static method Main()
    var m: Meter := new WriteOnly();
    m.Value := 3;
  end Main;
end Program;
