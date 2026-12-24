//! case: s9_2_5001
//! doc: spec
//! section: 9.2
//! title: a record whose every field is equality skip makes every pair equal
//! rule: All members skipped. A record whose every storage component is
//!   equality-skipped has an empty participating set and takes the
//!   zero-auto-property equality and hashing semantics above (`with` and
//!   `ToString` are unaffected — the storage is present): every pair of values
//!   equal, a fixed implementation-defined hash, `ToString` rendering the
//!   auto-properties, skipped or not. Defined, no diagnostic — the zero-property
//!   record draws none, and an all-skipped record is the same value
//!   semantically.
//! cites: 9.2, 8.3
//! expect: run
//! stdout: True
//! notes: the participating set is empty, so the two values differ in no
//!     participating member; r49-m16b-11173 corpus-candidates/s9_2_0101.bzl.
module Conf;

public record Skipped(X: int equality skip);

public class Program
  public static method Main()
    var a := new Skipped(1);
    var b := new Skipped(2);
    Console.WriteLine(a = b);
  end Main;
end Program;
