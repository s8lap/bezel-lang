//! case: s9_2_5003
//! doc: spec
//! section: 9.2
//! title: a dictionary keyed by a record whose every field is equality skip finds an equal key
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
//! notes: the key's hash is the fixed constant and every pair is equal, so the
//!     lookup finds the entry written under the other value; r49-m16b-11173
//!     corpus-candidates/s9_2_0103.bzl.
module Conf;

import System.Collections.Generic;

public record Skipped(X: int equality skip);

public class Program
  public static method Main()
    var d := new Dictionary<Skipped, int>();
    d.Add(new Skipped(1), 7);
    Console.WriteLine(d.ContainsKey(new Skipped(2)));
  end Main;
end Program;
