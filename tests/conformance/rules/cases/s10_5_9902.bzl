//! case: s10_5_9902
//! doc: spec
//! section: 10.5
//! title: an enum listing IComparable of itself whose CompareTo is private is rejected
//! rule: A member **matches** an interface member when it is declared `public`
//! cites: 10.5, 14.2
//! expect: reject
//! diagnostic: public
//! notes: Harvested from the #9398 review (r43-rev-m190-9398; probe set
//!   r43-m190-9398/probes/corpus-candidates, file 05_nonpublic).
module Conf;

import System;

public enum Prio: IComparable<Prio>
  Low, Medium, High;

  private method CompareTo(other: Prio): int => 0;
end Prio;

public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
