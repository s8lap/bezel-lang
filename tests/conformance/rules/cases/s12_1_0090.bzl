//! case: s12_1_0090
//! doc: spec
//! section: 12.1
//! title: an override with the protected setter of its base repeats the visibility
//! rule: Each accessor has the visibility of the one it overrides (§13.6), and `set(owned)`
//!   overrides `set(owned)` only (§23.3).
//! cites: 12.1, 13.6
//! expect: run
//! output: 4
module Conf;

public class Gauge
  protected _level: int := 1;

  public virtual property Level: int
    get => _level;
    protected set => _level := value;
  end Level;

  public method Raise()
    Level := _level + 1;
  end Raise;
end Gauge;

public class Doubling: Gauge
  public override property Level: int
    get => _level;
    protected set => _level := value * 2;
  end Level;
end Doubling;

public class Program
  public static method Main()
    var g: Gauge := new Doubling();
    g.Raise();
    Console.WriteLine(g.Level);
  end Main;
end Program;
