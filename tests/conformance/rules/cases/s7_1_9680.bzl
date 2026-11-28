//! case: s7_1_9680
//! doc: spec
//! section: 7.1
//! title: a Stream? parameter accepts a Stream subclass instance and null
//! rule: A non-nullable reference type implicitly converts to its nullable form.
//! cites: 7.1, 7.4, 6.6
//! expect: run
//! output: 4500
//! issue: 9787
//! notes: Harvested from the #9787 review (r43-rev-c225-9787, probe p01_param). Stream is an abstract class
//!   (stdlib 7.1) so Stream? is its nullable form. Use(s: Stream?) narrows with `s <> null`, stores
//!   Position := 4 and reads Position + Length. Mem's Length is 42.
module Conf;

import System.IO;

public class C
  static method Use(s: Stream?): long
    if s <> null then
      s.Position := 4L;
      return s.Position + s.Length;
    end if;
    return -1L;
  end Use;

  public static method Main(): int
    var total: long := 0L;
    for var i in 0..<100 do
      using var m := new Mem();
      total += Use(m);
      total += Use(null);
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
