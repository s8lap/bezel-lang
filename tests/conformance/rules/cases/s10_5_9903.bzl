//! case: s10_5_9903
//! doc: spec
//! section: 10.5
//! title: an enum listing IComparable of itself with a matching public CompareTo is accepted
//! rule: The enum must provide matching public members for every interface member
//! cites: 14.2, 11.2
//! expect: run
//! stdout: ok
//! notes: Harvested from the #9398 review (r43-rev-m190-9398; probe set
//!   r43-m190-9398/probes/corpus-candidates, file e01_matching). Accepting twin of the
//!   enum-interface-conformance rejects.
module Conf;

import System;

public enum Prio: IComparable<Prio>
  Low, Medium, High;

  public method CompareTo(other: Prio): int => 0;
end Prio;

public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
