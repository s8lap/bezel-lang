//! case: s7_1_9681
//! doc: spec
//! section: 7.1
//! title: an Array<Stream?> holds a Stream and null, and an element read narrows
//! rule: A non-nullable reference type implicitly converts to its nullable form.
//! cites: 7.1, 7.4
//! expect: run
//! output: 4300
//! issue: 9787
//! notes: Harvested from the #9787 review (r43-rev-c225-9787, probe p07_array). arr.Add(m) converts Stream to
//!   Stream?; arr[0] narrows to non-null for .Length; arr[1] is null.
module Conf;

import System.IO;

public class C
  public static method Main(): int
    var total: long := 0L;
    for var i in 0..<100 do
      using var m := new Mem();
      var arr := new Array<Stream?>();
      arr.Add(m);
      arr.Add(null);
      var x := arr[0];
      if x <> null then total += x.Length; end if;
      var y := arr[1];
      if y = null then total += 1L; end if;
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
