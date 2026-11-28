//! case: l7_1_9671
//! doc: stdlib
//! section: 7.1
//! title: Position, Length and the Can* properties read through a Stream local in an interpolation
//! rule: are `abstract` — every concrete stream supplies them.
//! cites: 7.1, 18.5
//! expect: run
//! stdout: pos=100 len=42 r=True w=False s=True
//! issue: 9534
//! notes: Harvested from the #9534 review (r43-rev-c220-9534, probe p1, interpolation leg). Mem4 is held in a
//!   Stream local, so every read dispatches to the concrete stream (7.1). Position is Mem4's getter,
//!   stored 0 plus 100; Length is Mem's 42; CanRead, CanWrite and CanSeek are Mem's true, false, true,
//!   rendered True, False, True (8.5).
module Conf;

import System.IO;

public class C
  public static method Main()
    using var m4 := new Mem4();
    var s: Stream := m4;
    Console.WriteLine($"pos={s.Position} len={s.Length} r={s.CanRead} w={s.CanWrite} s={s.CanSeek}");
  end Main;
end C;

public class Mem: Stream
  protected _pos: int := 0;
  public override property CanRead: bool => true;
  public override property CanWrite: bool => false;
  public override property CanSeek: bool => true;
  public override method Read(buffer: Array<byte>, offset: int, count: int): int
    return 0;
  end Read;
  public override method Write(buffer: Array<byte>, offset: int, count: int)
  end Write;
  public override method Flush()
  end Flush;
  public override method Seek(offset: long, origin: SeekOrigin): long
    _pos := int(offset);
    return offset;
  end Seek;
  public override property Length: long => 42L;
  public override property Position: long
    get => long(_pos);
    set => do _pos := int(value); end;
  end Position;
end Mem;

public class Mem4: Mem
  public override property Position: long
    get => long(_pos) + 100L;
    set => do _pos := int(value); end;
  end Position;
end Mem4;
