//! case: l7_1_9670
//! doc: stdlib
//! section: 7.1
//! title: compound assignment and ++/-- through a Stream-typed parameter reach the override's setter
//! rule: public abstract property Position: long;
//! cites: 7.1, 6.6, 17.6
//! expect: run
//! output: 7
//!   7
//!   807
//! issue: 9534
//! notes: Harvested from the #9534 review (r43-rev-c220-9534, probe p1, first legs). Bump(s) runs Position +=
//!   3, ++, *= 2, -- on a Stream parameter; each is a getter read then a setter store (6.6, 17.6)
//!   dispatched to the concrete stream's override (7.1 makes Position abstract). Mem: 0 -> 3 -> 4 -> 8 ->
//!   7, prints 7. Mem3 inherits Mem's override, so 7 again. Mem4's getter adds 100 to the stored value:
//!   read 100, store 103; read 203, store 204; read 304, store 608; read 708, store 707; the final getter
//!   read is 807.
module Conf;

import System.IO;

public class C
  public static method Bump(s: Stream)
    s.Position += 3L;
    s.Position++;
    s.Position *= 2L;
    s.Position--;
    Console.WriteLine(s.Position);
  end Bump;

  public static method Main()
    using var m := new Mem();
    C.Bump(m);
    using var m3 := new Mem3();
    C.Bump(m3);
    using var m4 := new Mem4();
    C.Bump(m4);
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

public class Mem3: Mem
end Mem3;

public class Mem4: Mem3
  public override property Position: long
    get => long(_pos) + 100L;
    set => do _pos := int(value); end;
  end Position;
end Mem4;
