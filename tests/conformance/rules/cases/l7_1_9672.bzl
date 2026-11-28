//! case: l7_1_9672
//! doc: stdlib
//! section: 7.1
//! title: Position stores inside a lambda and loops on a Stream local reach the override's setter
//! rule: public abstract property Position: long;
//! cites: 7.1, 6.6, 17.6, 27.5
//! expect: run
//! output: 320
//!   623
//!   3
//! issue: 9534
//! notes: Harvested from the #9534 review (r43-rev-c220-9534, probe p1, lambda and loop legs). Each += 10 on
//!   Mem4 reads (stored + 100), adds 10 and stores that: the stored value grows by 110 per call. Two
//!   calls of the lambda store 220, read 320. Each ++ stores read + 1, so the stored value grows by 101:
//!   three iterations store 220 + 303 = 523, read 623. On Mem the while loop adds 0, 1, 2 to a stored 0:
//!   3.
module Conf;

import System.IO;

public class C
  public static method Main()
    using var m := new Mem();
    using var m4 := new Mem4();
    var s: Stream := m4;
    var f := lambda() => do s.Position += 10L; end;
    f();
    f();
    Console.WriteLine(s.Position);
    for var i in 0 ..< 3 do
      s.Position++;
    end for;
    Console.WriteLine(s.Position);
    var n := 0;
    while n < 3 do
      m.Position += long(n);
      n++;
    end while;
    Console.WriteLine(m.Position);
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
