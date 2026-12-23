//! case: s12_3_0002
//! doc: spec
//! section: 12.3
//! title: `base.P` and `base[i]` read and assign through the base accessors
//! rule: `base.P` and `base[i]` reach the base class's property and indexer in the same way: a
//!   read runs the base `get`, and an assignment runs the base `set`.
//! cites: 12.3
//! expect: run
//! output: 101 114 <x!>
module Conf;

public class Table
  private owned _values: Array<int> := [1, 2, 3];
  private _name: string := "t";

  public virtual property [i: int]: int
    get => _values[i];
    set => _values[i] := value;
  end;

  public virtual property Name: string
    get => _name;
    set => _name := value;
  end Name;
end Table;

public class Shifted: Table
  public override property [i: int]: int
    get => base[i] + 100;
    set => do
      base[i] := value * 2;
    end;
  end;

  public override property Name: string
    get => "<" + base.Name + ">";
    set => do
      base.Name := value + "!";
    end;
  end Name;
end Shifted;

public class Program
  public static method Main()
    using var s := new Shifted();
    var t: Table := s;
    t[1] := 7;
    t.Name := "x";
    Console.WriteLine($"{t[0]} {t[1]} {t.Name}");
  end Main;
end Program;
