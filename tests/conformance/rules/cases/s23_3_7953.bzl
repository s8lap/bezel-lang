//! case: s23_3_7953
//! doc: spec
//! section: 23.3
//! title: an abstract property and an interface property may write accessors without a body
//! rule: where every accessor is written this way
//! cites: 23.3, 11.2, 12.5
//! expect: quiet
//! issue: 11434
module Conf;

public abstract class Meter
  public abstract property Value: int
    get;
    set;
  end Value;
end Meter;

public interface IGauge
  property Level: int
    get;
    set;
  end Level;
end IGauge;
