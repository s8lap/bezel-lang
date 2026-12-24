//! case: s9_2_5004
//! doc: spec
//! section: 9.2
//! title: a generic record whose every field is equality skip makes every pair equal
//! rule: All members skipped. A record whose every storage component is
//!   equality-skipped has an empty participating set and takes the
//!   zero-auto-property equality and hashing semantics above (`with` and
//!   `ToString` are unaffected — the storage is present): every pair of values
//!   equal, a fixed implementation-defined hash, `ToString` rendering the
//!   auto-properties, skipped or not. Defined, no diagnostic — the zero-property
//!   record draws none, and an all-skipped record is the same value
//!   semantically.
//! cites: 9.2, 14.1
//! expect: run
//! stdout: True
//! notes: the empty participating set is computed per type, so the generic record
//!     behaves as the closed one does; r49-m16b-11173
//!     corpus-candidates/s9_2_0104.bzl.
module Conf;

public record Skipped<T>(X: T equality skip);

public class Program
  public static method Main()
    Console.WriteLine(new Skipped<int>(1) = new Skipped<int>(2));
  end Main;
end Program;
