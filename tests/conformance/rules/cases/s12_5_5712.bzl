//! case: s12_5_5712
//! doc: spec
//! section: 12.5
//! title: a concrete subclass of Encoding that overrides every abstract member is admitted
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 3.2
//! expect: accept
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES).
module Conf;
import System;
// trace: the nine abstract methods and the abstract readonly property Name of Encoding (stdlib 3.2) are all overridden, so the concrete subclass satisfies 12.5.
public class MyEncoding : Encoding
  public constructor() end constructor;
  public override property Name: string => "E";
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
