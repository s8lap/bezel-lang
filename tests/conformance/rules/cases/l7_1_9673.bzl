//! case: l7_1_9673
//! doc: stdlib
//! section: 7.1
//! title: a re-overriding setter and the Can* and Length reads are dispatched through a Stream parameter
//! rule: public abstract property Position: long;
//! cites: 7.1, 6.6, 17.6
//! expect: run
//! output: 6
//!   42
//!   True
//!   False
//!   True
//!   119218
//!   42
//!   True
//!   False
//!   True
//!   6
//!   7
//!   False
//!   True
//!   False
//! issue: 9534
//! notes: Harvested from the #9534 review (r43-rev-c220-9534, probe d). Bump(s) runs +=3, ++, *=2, -=1, --
//!   then prints Position, Length, CanRead, CanWrite, CanSeek. Mem: 3, 4, 8, 7, 6 then 42, True, False,
//!   True. Mem2 reads stored + 1000 and stores 2 * value: stored 2006, 6014, 28056, 58110, 118218, so the
//!   final read is 119218; Length and Can* are inherited from Mem. Other stores the value as written: 6;
//!   Length 7; its Can* are False, True, False.
module Conf;

import System.IO;

public class C
  public static method Bump(s: Stream)
    s.Position += 3L;
    s.Position++;
    s.Position *= 2L;
    s.Position -= 1L;
    s.Position--;
    Console.WriteLine(s.Position);
    Console.WriteLine(s.Length);
    Console.WriteLine(s.CanRead);
    Console.WriteLine(s.CanWrite);
    Console.WriteLine(s.CanSeek);
  end Bump;

  public static method Main()
    using var m := new Mem();
    C.Bump(m);
    using var m2 := new Mem2();
    C.Bump(m2);
    using var o := new Other();
    C.Bump(o);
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

public class Other: Stream
  public p: long := 0L;
  public override property CanRead: bool => false;
  public override property CanWrite: bool => true;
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
  public override property Length: long => 7L;
  public override property Position: long
    get => p;
    set => do
      if value < 0L then throw new InvalidOperationException("neg"); end;
      p := value;
    end;
  end Position;
end Other;
