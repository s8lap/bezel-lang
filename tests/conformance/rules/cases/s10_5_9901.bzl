//! case: s10_5_9901
//! doc: spec
//! section: 10.5
//! title: an enum listing IComparable of itself with no CompareTo is rejected
//! rule: The enum must provide matching public members for every interface member
//! cites: 14.2, 11.2
//! expect: reject
//! diagnostic: CompareTo
//! notes: Harvested from the #9398 review (r43-rev-m190-9398; probe set
//!   r43-m190-9398/probes/corpus-candidates, file 04_missing).
module Conf;

import System;

public enum Prio: IComparable<Prio>
  Low, Medium, High;
end Prio;

public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
