//! case: s10_5_9900
//! doc: spec
//! section: 10.5
//! title: an enum listing IComparable of itself whose CompareTo takes an int is rejected
//! rule: The enum must provide matching public members for every interface member
//! cites: 14.2, 11.2
//! expect: reject
//! diagnostic: CompareTo
//! notes: Harvested from the #9398 review (r43-rev-m190-9398; probe set
//!   r43-m190-9398/probes/corpus-candidates, file 00_wrong_param).
module Conf;

import System;

public enum Prio: IComparable<Prio>
  Low, Medium, High;

  public method CompareTo(other: int): int => 0;
end Prio;

public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
