//! case: s9_4_9923
//! doc: spec
//! section: 9.4
//! title: assigning Start of a Span reached through a narrowed nullable local
//!   is rejected
//! rule: Properties auto-generated from positional fields are read-only.
//! cites: 9.4, 9.1, 7.4
//! expect: reject
//! diagnostic: read-only
//! notes: Harvested from the #9393 review (r43-rev-m186-9393, probe
//!   r01_span_nullable). Span<byte> is a positional record whose components are
//!   read-only; the receiver is narrowed non-null first so the only error ground
//!   is the store. The accepting twins are s9_4_9925 and s2_3_9911. The wording
//!   is reported, not gated.
module Conf;

import System;

public class Program
  public static method Main()
    using var b := new OwningBuffer<byte>(4);
    var s: Span<byte>? := b.AsSpan();
    if s <> null then
      s.Start := 3;
    end;
  end Main;
end Program;
