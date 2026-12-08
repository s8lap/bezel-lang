//! case: l7_1_5703
//! doc: stdlib
//! section: 7.1
//! title: a concrete Stream subclass that supplies every abstract member is admitted
//! rule: `Read`/`Write(buffer, offset, count)`, `Flush`, `Seek`, `Length`, `Position`, and the
//!   `CanRead`/`CanWrite`/`CanSeek` properties are `abstract` — every concrete stream supplies them.
//! cites: 7.1, spec 12.5
//! expect: accept
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES).
module Conf;
import System.IO;
// trace: Read, Write, Flush, Seek, Length, Position, CanRead, CanWrite and CanSeek (stdlib 7.1) are each overridden, so Mem is a legal concrete stream.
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
  public override method Seek(offset: long, origin: SeekOrigin): long
    return offset;
  end Seek;
  public override property Length: long => 42L;
  public override property Position: long
    get => 0L;
    set => do end;
  end;
end Mem;
