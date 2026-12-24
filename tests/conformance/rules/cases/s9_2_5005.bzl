//! case: s9_2_5005
//! doc: spec
//! section: 9.2
//! title: a record whose only field is a skipped class component makes every pair equal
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
//! notes: the skipped component's own reference equality never participates;
//!     r49-m16b-11173 corpus-candidates/s9_2_0105.bzl.
module Conf;

public class Holder
  public N: int := 1;
end Holder;

public record Skipped(X: Holder equality skip);

public class Program
  public static method Main()
    using var a := new Holder();
    using var b := new Holder();
    Console.WriteLine(new Skipped(a) = new Skipped(b));
  end Main;
end Program;
