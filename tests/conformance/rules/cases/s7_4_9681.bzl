//! case: s7_4_9681
//! doc: spec
//! section: 7.4
//! title: comparing a Stream? local against null and assigning null to it follow the held value
//! rule: Member access, method calls, and indexing on a nullable value are compile errors unless the compiler has narrowed it to non-null
//! cites: 7.4, 7.3, 12.3
//! expect: run
//! output: 1100
//! issue: 9787
//! notes: Harvested from the #9787 review (r43-rev-c225-9787, probe p04_nullops). `s` holds m, is tested, then
//!   assigned null and tested again.
module Conf;

import System.IO;

public class C
  public static method Main(): int
    var n := 0;
    for var i in 0..<100 do
      using var m := new Mem();
      var s: Stream? := m;
      if s <> null then n += 1; end if;
      if s = null then n += 1000; end if;
      s := null;
      if s = null then n += 10; end if;
      if s <> null then n += 1000; end if;
    end for;
    Console.WriteLine(n);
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
