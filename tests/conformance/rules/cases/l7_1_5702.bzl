//! case: l7_1_5702
//! doc: stdlib
//! section: 7.1
//! title: a concrete Stream subclass that leaves the abstract Seek method unimplemented is rejected
//! rule: `Read`/`Write(buffer, offset, count)`, `Flush`, `Seek`, `Length`, `Position`, and the
//!   `CanRead`/`CanWrite`/`CanSeek` properties are `abstract` — every concrete stream supplies them.
//! cites: 7.1, spec 12.5
//! expect: reject
//! diagnostic: abstract member
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES). Accepting
//!   twin is l7_1_5703.
module Conf;
import System.IO;
// trace: stdlib 7.1 lists Seek among the members every concrete stream supplies (abstract); Mem is concrete and overrides every other abstract member but not Seek. Accepting twin is l7_1_5703.
public class Mem : Stream
  public constructor() end constructor;
  public override property CanRead: bool => true;
  public override property CanWrite: bool => false;
  public override property CanSeek: bool => false;
  public override method Read(buffer: Array<byte>, offset: int, count: int): int
    return 0;
  end Read;
  public override method Write(buffer: Array<byte>, offset: int, count: int)
  end Write;
  public override method Flush()
  end Flush;
  public override property Length: long => 42L;
  public override property Position: long
    get => 0L;
    set => do end;
  end;
end Mem;
