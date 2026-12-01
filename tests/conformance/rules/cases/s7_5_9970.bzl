//! case: s7_5_9970
//! doc: spec
//! section: 7.5
//! title: a null-conditional Column read on a SerializationException-bound T equals the plain read
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is always
//!   nullable
//! cites: 7.5, 14.2, 2.15
//! expect: run
//! output: True True
//! issue: 9941
//! notes: A JSON type mismatch sets Column (stdlib §2.15), so the plain read is non-null; the `?.` read on
//!   a non-null receiver performs the same access, so the two agree and the chain is non-null. Before
//!   the #9941 fix the `?.` read of a type-parameter receiver lowered to null. Harvested from the
//!   #9941 review (rev-m07m19).
module Conf;

import System.Serialization;

public record Pt(X: int): ISerializable, IDeserializable;

public class Program
  static method Where<T>(e: T): string where T: SerializationException
    var c1 := e?.Column;
    var c2 := e.Column;
    return $"{c1 = c2} {c1 <> null}";
  end Where;
  public static method Main()
    try
      var p := Json.Parse<Pt>("{\"X\": \"bad\"}");
      Console.WriteLine("no fault");
    catch
      var e: SerializationException => Console.WriteLine(Where(e))
    end;
  end Main;
end Program;
