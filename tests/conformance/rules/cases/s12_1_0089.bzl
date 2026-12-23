//! case: s12_1_0089
//! doc: spec
//! section: 12.1
//! title: an override may not widen the visibility of a protected setter
//! rule: Each accessor has the visibility of the one it overrides (§13.6), and `set(owned)`
//!   overrides `set(owned)` only (§23.3).
//! cites: 12.1, 13.6
//! expect: reject
//! diagnostic: visib
//! issue: 11266
module Conf;

public class Gauge
  protected _level: int := 1;

  public virtual property Level: int
    get => _level;
    protected set => _level := value;
  end Level;
end Gauge;

public class OpenGauge: Gauge
  public override property Level: int
    get => _level;
    set => _level := value;
  end Level;
end OpenGauge;

public class Program
  public static method Main()
    var g: Gauge := new OpenGauge();
    Console.WriteLine(g.Level);
  end Main;
end Program;
