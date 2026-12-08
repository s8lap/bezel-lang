//! case: s12_5_5711
//! doc: spec
//! section: 12.5
//! title: a concrete subclass of Encoding that leaves the abstract Name property unimplemented is rejected
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 3.2
//! expect: reject
//! diagnostic: abstract member
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES). Accepting
//!   twin is s12_5_5712.
module Conf;
import System;
// trace: stdlib 3.2 declares Encoding's nine methods and the readonly property Name abstract; MyEncoding is concrete and overrides all nine methods but not Name, so 12.5 is violated. Accepting twin is s12_5_5712.
public class MyEncoding : Encoding
  public constructor() end constructor;
  public override method GetBytes(s: string): owned Array<byte>
    return new Array<byte>(0);
  end GetBytes;
  public override method GetString(bytes: Array<byte>): string
    return "";
  end GetString;
  public override method GetString(bytes: ReadOnlySpan<byte>): string
    return "";
  end GetString;
  public override method GetString(bytes: ReadOnlyArraySpan<byte>): string
    return "";
  end GetString;
  public override method GetByteCount(s: string): int
    return 0;
  end GetByteCount;
  public override method GetBytes(s: string, destination: Span<byte>): int
    return 0;
  end GetBytes;
  public override method GetByteCount(s: ReadOnlyStringSpan): int
    return 0;
  end GetByteCount;
  public override method GetBytes(s: ReadOnlyStringSpan, destination: Span<byte>): int
    return 0;
  end GetBytes;
  public override method GetBytes(s: ReadOnlyStringSpan): owned Array<byte>
    return new Array<byte>(0);
  end GetBytes;
end MyEncoding;
