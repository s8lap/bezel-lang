//! case: s5_1_9900
//! doc: spec
//! section: 5.1
//! title: a byte count argument widens implicitly to the int count parameter of a Stream receiver's Read
//! rule: Widening from unsigned to a strictly larger signed type (e.g. `byte → short`, `ushort →
//!   int`) is permitted because no value is lost.
//! cites: 5.1, 22.5, 7.1
//! expect: run
//! stdout: 200
//! notes: Harvested from the F9 #1394 review (r43-r43-rev-c137-f9-ff2, probe
//!   n09b_mem_byte_count_200). `Mem` is a user-written Stream subclass (stdlib 7.1:
//!   Read/Write/Flush/Seek/Length/Position and CanRead/CanWrite/CanSeek are the override points). c
//!   is `byte(200)` (an unsigned 8-bit value, so it must not be sign-extended to -56); the 256
//!   stored bytes are read with count 200: 200.
module Conf;

import System.IO;

class C
  public static method Main(): int
    using var m := new Mem();
    var s: Stream := m;
    using var a := new Array<byte>(256, byte(7));
    m.Write(a, 0, 256);
    _ := m.Seek(0L, SeekOrigin.Begin);
    using var b := new Array<byte>(256, byte(0));
    var c: byte := byte(200);
    var n := s.Read(b, 0, c);
    Console.WriteLine(n);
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
