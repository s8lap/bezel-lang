//! case: l7_1_9674
//! doc: stdlib
//! section: 7.1
//! title: an exception from a Stream's Position setter propagates out of a store through a Stream local
//! rule: public abstract property Position: long;
//! cites: 7.1, 6.6, 23.3, 31.2
//! expect: run
//! output: caught
//!   0
//!   caught again
//!   4
//! issue: 9534
//! notes: Harvested from the #9534 review (r43-rev-c220-9534, probe d, setter-exception leg). Other's Position
//!   setter throws InvalidOperationException for a negative value and otherwise stores it. s.Position :=
//!   -1L calls it, so the exception reaches the handler (prints caught) and the stored value is untouched
//!   (0). s.Position := 4L stores 4. The compound s.Position -= 10L reads 4 and stores -6, which the
//!   setter refuses, so the handler runs again (caught again) and the position is still 4 (6.6: getter
//!   once, then the store).
module Conf;

import System.IO;

public class C
  public static method Main()
    using var o := new Other();
    var s: Stream := o;
    try
      s.Position := -1L;
    catch
      InvalidOperationException => Console.WriteLine("caught"),
    end try;
    Console.WriteLine(s.Position);
    s.Position := 4L;
    try
      s.Position -= 10L;
    catch
      InvalidOperationException => Console.WriteLine("caught again"),
    end try;
    Console.WriteLine(s.Position);
  end Main;
end C;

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
