//! case: s7_10_9680
//! doc: spec
//! section: 7.10
//! title: a generic Box<Stream?> and Box<Stream> and an identity method over a Stream? keep the nullable type
//! rule: Inside an unconstrained generic body, `T` is treated conservatively as possibly nullable.
//! cites: 7.10, 7.1, 14.1
//! expect: run
//! output: 15300
//! issue: 9787
//! notes: Harvested from the #9787 review (r43-rev-c225-9787, probe p12_generic). T is instantiated at Stream?
//!   and Stream. Box<Stream?> holds m (non-null) and null; Id<Stream?> returns its argument.
module Conf;

import System.IO;

public class Box<T>
  public v: T;

  public constructor(x: T)
    v := x;
  end constructor;
end Box;

public class C
  static method Id<T>(x: T): T
    return x;
  end Id;

  public static method Main(): int
    var total: long := 0L;
    for var i in 0..<100 do
      using var m := new Mem();
      var s: Stream? := m;
      var b := new Box<Stream?>(s);
      if b.v <> null then total += 1L; end if;
      var nb := new Box<Stream?>(null);
      if nb.v = null then total += 10L; end if;
      var c := new Box<Stream>(m);
      total += c.v.Length;
      var t: Stream? := Id(s);
      if t <> null then total += 100L; end if;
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
