//! case: s22_5_9913
//! doc: spec
//! section: 22.5
//! title: named arguments to a Stream receiver's Write are evaluated in call-site textual order
//! rule: A call's **supplied** argument expressions are evaluated in **call-site textual order** —
//!   left to right as written, for positional and named arguments alike; naming an argument changes
//!   which parameter it binds to, never when it runs
//! cites: 22.5, 7.1
//! expect: run
//! output: r c b o 1
//!   9
//! notes: Harvested from the F9 #1394 review (r43-r43-rev-c137-f9-ff2, probe
//!   n01w_mem_order). `Mem` is a user-written Stream subclass (stdlib 7.1:
//!   Read/Write/Flush/Seek/Length/Position and CanRead/CanWrite/CanSeek are the override points).
//!   `Write(count := Pr("c", 1), buffer := h.B("b"), offset := Pr("o", 1))` evaluates r, c, b, o in
//!   that order and writes the one byte at buf[1] (9); the stream is then read back at position 4:
//!   n = 1 and the byte 9.
module Conf;

import System.IO;

class H
  public owned st: Mem := new Mem();
  public owned buf: Array<byte> := new Array<byte>(4, byte(0));
  public method R(tag: string): Stream
    Console.Write(tag + " ");
    return st;
  end R;
  public method B(tag: string): Array<byte>
    Console.Write(tag + " ");
    return buf;
  end B;
end H;
class C
  public static method Pr(tag: string, v: int): int
    Console.Write(tag + " ");
    return v;
  end Pr;
  public static method Main(): int
    using var h := new H();
    using var a := new Array<byte>(4, byte(7));
    h.st.Write(a, 0, 4);
    _ := h.st.Seek(0L, SeekOrigin.Begin);
    h.buf[1] := byte(9);
    h.R("r").Write(count := Pr("c", 1), buffer := h.B("b"), offset := Pr("o", 1));
    _ := h.st.Seek(4L, SeekOrigin.Begin);
    using var x := new Array<byte>(1, byte(0));
    var n := h.st.Read(x, 0, 1);
    Console.WriteLine(n);
    Console.WriteLine(int(x[0]));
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
