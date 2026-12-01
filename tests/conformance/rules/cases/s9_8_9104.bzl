//! case: s9_8_9104
//! doc: spec
//! section: 9.8
//! title: a JSON text with the serialized optional fields missing reads them as default
//! rule: On read, a missing field yields `default(T)` instead of raising `SerializationException`; a present field is read normally.
//! cites: 9.8, 2.15, 17.11
//! expect: run
//! stdout: True True 3 tt
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe o4_min_clean, read
//!   side over JSON text. The input omits A and B; the read yields default(T) for each (null
//!   for a nullable) and does not raise; present K and T are read normally. Trace: A null, B
//!   null, K 3, T tt. A twin that omits the non-optional K would raise (the same section's
//!   missing-required rule).
module Conf;

import System.Serialization;

public record R(A: string? serialized optional, B: int? serialized optional, K: int, T: string): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var r := Json.Parse<R>("{\"K\": 3, \"T\": \"tt\"}");
    Console.WriteLine($"{r.A = null} {r.B = null} {r.K} {r.T}");
  end Main;
end Program;
