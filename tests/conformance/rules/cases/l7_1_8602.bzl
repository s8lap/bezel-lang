//! case: l7_1_8602
//! doc: stdlib
//! section: 7.1
//! title: the ReadAll convenience of Stream is a fixed base implementation and not an override point
//! rule: The span overloads `Read(Span<byte>)`/`Write(ReadOnlySpan<byte>)`
//!   and the `ReadAll`/`ReadAllAsync` conveniences are fixed base
//!   implementations over the windowed/async forms — not override points. …
//!   An `override` that matches no visible virtual member is a compile error
//! cites: 7.1, 12.1
//! expect: reject
//! diagnostic: matches no virtual member
//! notes: rvm-11327 review, probes/i_stream_readall_override. `Stream`'s
//!   override points are the windowed `Read(buffer: Array<byte>, offset: int,
//!   count: int): int`, the windowed `Write`, `Flush`, `Seek`, `Length`,
//!   `Position` and the `Can*` properties; `ReadAll` is a convenience written
//!   over the windowed form, so a subclass that declares `override ReadAll`
//!   matches no virtual member at all.
module M;
import System;
import System.IO;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
public abstract class S: Stream
  public override method ReadAll(): owned Array<byte> => new Array<byte>(0, 0);
end S;
