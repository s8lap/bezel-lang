//! case: s22_5_9915
//! doc: spec
//! section: 22.5
//! title: a named buffer argument selects the Span overload of a Stream receiver's Read
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5, 7.1
//! expect: run
//! output: 4
//!   7
//! notes: Harvested from the F9 #1394 review (r43-r43-rev-c137-f9-ff2, probe
//!   n05e_mem_span_named). `Mem` is a user-written Stream subclass (stdlib 7.1:
//!   Read/Write/Flush/Seek/Length/Position and CanRead/CanWrite/CanSeek are the override points).
//!   `s.Read(buffer := b.AsSpan())` names the only parameter of the span overload `Read(buffer:
//!   Span<byte>)` (stdlib 7.1): four bytes are read: prints 4 and 7.
module Conf;

import System.IO;

class C
  public static method Main(): int
    using var m := new Mem();
    var s: Stream := m;
    using var a := new Array<byte>(4, byte(7));
    m.Write(a, 0, 4);
    _ := m.Seek(0L, SeekOrigin.Begin);
    using var b := new Array<byte>(256, byte(0));
    var n := s.Read(buffer := b.AsSpan());
    Console.WriteLine(n);
    Console.WriteLine(int(b[0]));
    return 0;
  end Main;
end C;
public class Mem: Stream
  private owned _data: Array<byte> := new Array<byte>(1024, byte(0));
  private _len: int := 0;
  private _pos: int := 0;
  public mode: int := 0;
  public override property CanRead: bool => true;
  public override property CanWrite: bool => true;
  public override property CanSeek: bool => true;
  public override method Read(buffer: Array<byte>, offset: int, count: int): int
    if mode = 1 then throw new InvalidOperationException("boom-read"); end;
    if mode = 2 then return 100; end;
    if mode = 3 then buffer.Add(byte(7)); buffer.Add(byte(8)); end;
    var n := 0;
    while n < count and _pos < _len do
      buffer[offset + n] := _data[_pos]; _pos += 1; n += 1;
    end;
    return n;
  end Read;
  public override method Write(buffer: Array<byte>, offset: int, count: int)
    if mode = 1 then throw new InvalidOperationException("boom-write"); end;
    var i := 0;
    while i < count do
      _data[_len] := buffer[offset + i]; _len += 1; i += 1;
    end;
  end Write;
  public override method Flush()
  end Flush;
  public override method Seek(offset: long, origin: SeekOrigin): long
    _pos := int(offset);
    return offset;
  end Seek;
  public override property Length: long => long(_len);
  public override property Position: long
    get => long(_pos);
    set => do _pos := int(value); end;
  end;
end Mem;
