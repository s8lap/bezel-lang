//! case: s9_4_9924
//! doc: spec
//! section: 9.4
//! title: assigning Start of a Span reached through a generic Span<T> parameter
//!   is rejected
//! rule: Properties auto-generated from positional fields are read-only.
//! cites: 9.4, 9.1
//! expect: reject
//! diagnostic: read-only
//! notes: Harvested from the #9393 review (r43-rev-m186-9393, probe
//!   r02_span_in_generic). The receiver is a Span<T> parameter, a legal
//!   expression, so the only error ground is the store. The accepting twins are
//!   s9_4_9925 and s2_3_9911. The wording is reported, not gated.
module Conf;

import System;

public class Program
  public static method F<T>(s: Span<T>): int
    s.Start := 1;
    return 0;
  end F;

  public static method Main()
  end Main;
end Program;
