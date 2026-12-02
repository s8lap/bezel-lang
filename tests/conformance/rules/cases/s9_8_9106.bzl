//! case: s9_8_9106
//! doc: spec
//! section: 9.8
//! title: nullable components whose payload starts with a zero byte round-trip through Binary
//! rule: a nullable `T?` whose `T` is admissible as a serialized component (encoded as the value or `WriteNull`/`TryReadNull`)
//! cites: 9.8, 2.15
//! expect: run
//! output: 256 0 True x 0
//!  True True True True True
//! issue: 9944
//! notes: Harvested from rev-m99 (cc_nullable_zero_leading_shapes). int 256, decimal 0 and long 0 are non-null values, a nested record and a char complete the shapes; the second line is the all-null twin.
module Conf;
// trace: a non-null T? component is encoded as the value, a null one as WriteNull, and TryReadNull answers per value; W(256, 0m, N(0), 'x', 0L) reads back 256 0 (decimal zero) True (C non-null) x 0; the all-null record reads back null in every component, so the five comparisons print True.
import System.Serialization;

public record N(V: int): ISerializable, IDeserializable;
public record W(A: int?, B: decimal?, C: N?, D: char?, E: long?): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var bw := Binary.ToBytes(new W(256, 0m, new N(0), 'x', 0L));
    var w := Binary.Parse<W>(bw.AsReadOnlySpan());
    Console.WriteLine($"{w.A} {w.B} {w.C <> null} {w.D} {w.E}");
    using var bn := Binary.ToBytes(new W(null, null, null, null, null));
    var n := Binary.Parse<W>(bn.AsReadOnlySpan());
    Console.WriteLine($"{n.A = null} {n.B = null} {n.C = null} {n.D = null} {n.E = null}");
  end Main;
end Program;
