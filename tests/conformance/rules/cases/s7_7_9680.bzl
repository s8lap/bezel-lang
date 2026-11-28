//! case: s7_7_9680
//! doc: spec
//! section: 7.7
//! title: ?? over a Stream? yields the left operand when non-null and the right when null
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7, 7.1
//! expect: run
//! output: 104800
//! issue: 9787
//! notes: Harvested from the #9787 review (r43-rev-c225-9787, probe p05_coalesce). Mem2 derives from Mem and
//!   overrides Position (getter adds 1000, setter doubles the stored value), so the result tells which
//!   operand `??` yielded.
module Conf;

import System.IO;

public class C
  public static method Main(): int
    var total: long := 0L;
    for var i in 0..<100 do
      using var m := new Mem();
      using var m2 := new Mem2();
      var s: Stream? := null;
      var t: Stream := s ?? m;
      total += t.Length;
      var u: Stream? := m2;
      var v: Stream := u ?? m;
      v.Position := 3L;
      total += v.Position;
    end for;
    Console.WriteLine(total);
    return 0;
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

public class Mem2: Mem
  public override property Position: long
    get => long(_pos) + 1000L;
    set => do _pos := int(value) * 2; end;
  end Position;
end Mem2;
