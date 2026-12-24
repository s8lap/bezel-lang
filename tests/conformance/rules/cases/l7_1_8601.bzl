//! case: l7_1_8601
//! doc: stdlib
//! section: 7.1
//! title: the span overload of Stream's Read is a fixed base implementation and not an override point
//! rule: The span overloads `Read(Span<byte>)`/`Write(ReadOnlySpan<byte>)`
//!   and the `ReadAll`/`ReadAllAsync` conveniences are fixed base
//!   implementations over the windowed/async forms — not override points. …
//!   Visibility, return type, parameter types, and parameter modifiers must
//!   match the base member exactly, with one allowance: an override may
//!   declare a parameter as `T?` where the overridden member declares `T`
//! cites: 7.1, 12.1
//! expect: reject
//! diagnostic: base member
//! notes: rvm-11327 review, probes/i_stream_span_override. `Stream`'s
//!   windowed `Read(buffer: Array<byte>, offset: int, count: int): int` is the
//!   abstract override point; the span overload is a fixed base implementation
//!   over it, so a subclass that declares `override Read(buffer: Span<byte>)`
//!   matches no override point at all.
module M;
import System;
import System.IO;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
public abstract class S: Stream
  public override method Read(buffer: Span<byte>): int => 0;
end S;
