//! case: s9_2_5002
//! doc: spec
//! section: 9.2
//! title: a set of records whose every field is equality skip holds one entry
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
//! stdout: 1
//! notes: the fixed implementation-defined hash puts the two values in one bucket,
//!     so the set keeps one entry; r49-m16b-11173
//!     corpus-candidates/s9_2_0102.bzl.
module Conf;

import System.Collections.Generic;

public record Skipped(X: int equality skip);

public class Program
  public static method Main()
    var s := new Set<Skipped>();
    s.Add(new Skipped(1));
    s.Add(new Skipped(2));
    Console.WriteLine(s.Count);
  end Main;
end Program;
