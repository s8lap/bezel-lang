//! case: s7_4_9680
//! doc: spec
//! section: 7.4
//! title: a Stream? narrowed to non-null is usable as a Stream argument
//! rule: Member access, method calls, and indexing on a nullable value are compile errors unless the compiler has narrowed it to non-null
//! cites: 7.4, 7.1
//! expect: run
//! output: 4800
//! issue: 9787
//! notes: Harvested from the #9787 review (r43-rev-c225-9787, probe p09_narrow_pass). `s` is a Stream? local
//!   holding m; inside `if s <> null` it is narrowed and passed to Take(s: Stream).
module Conf;

import System.IO;

public class C
  static method Take(s: Stream): long
    s.Position := 6L;
    return s.Position + s.Length;
  end Take;

  public static method Main(): int
    var total: long := 0L;
    for var i in 0..<100 do
      using var m := new Mem();
      var s: Stream? := m;
      if s <> null then
        total += Take(s);
      end if;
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
