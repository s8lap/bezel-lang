//! case: s12_1_8607
//! doc: spec
//! section: 12.1
//! title: a built-in base's members overridden at their declared signatures are admitted
//! rule: Visibility, return type, parameter types, and parameter modifiers
//!   must match the base member exactly, with one allowance: an override may
//!   declare a parameter as `T?` where the overridden member declares `T` …
//!   public abstract method Read(buffer: Array<byte>, offset: int, count:
//!   int): int;
//! cites: 12.1, 7.1
//! expect: run
//! output: 8
//! notes: rvm-11327 review, the admitting twin of s12_1_8601 to s12_1_8604:
//!   r49-m52-11327 corpus-candidates/11327_builtin_stream_valid_overrides_must_stay_admitted.bzl.
//!   The class supplies every abstract member of `Stream` at the signature the
//!   standard library declares, and the call through a `Stream`-typed receiver
//!   reaches the subclass's own body.
//!   The base declares `public abstract method Read(buffer: Array<byte>,
//!   offset: int, count: int): int;` (stdlib §7.1) — three parameters and the
//!   return type `int`.
module M;
import System;
import System.IO;
public class Mem: Stream
  public override property CanRead: bool => true;
  public override property CanWrite: bool => false;
  public override property CanSeek: bool => true;
  public override method Read(buffer: Array<byte>, offset: int, count: int): int
    buffer[offset] := 7;
    return 1;
  end Read;
  public override method Write(buffer: Array<byte>, offset: int, count: int)
  end Write;
  public override method Flush()
  end Flush;
  public override method Seek(offset: long, origin: SeekOrigin): long => offset;
  public override property Length: long => 42L;
  public override property Position: long => 0L;
end Mem;
public class Program
  public static method Main(): int
    using var m := new Mem();
    var s: Stream := m;
    using var buf := new Array<byte>(1, 0);
    Console.WriteLine(s.Read(buf, 0, 1) + int(buf[0]));
    return 0;
  end Main;
end Program;
