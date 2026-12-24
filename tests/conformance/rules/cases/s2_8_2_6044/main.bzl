//! case: s2_8_2_6044
//! doc: spec
//! section: 2.8.2
//! title: an imported method's array result keeps its element type for the importer
//! rule: A
//!   compiled artifact embeds its module's interface (§2.5). The interface's
//!   required capability is semantic; its format is implementation-defined
//!   (source text, serialized AST, IR, or any mix). It must be sufficient for
//!   a consumer, given only the artifact (and the artifacts of its
//!   dependencies, §2.8.3), to: 1. Type-check every well-formed use of the
//!   module's public surface: public (and, for cross-module derivation,
//!   `protected`) types and members, with full signatures
//! cites: 2.8.2, 2.8.3
//! expect: run
//! stdout: 2
//! issue: 6044
//! notes: The
//!   issue's own two-module program (#6044): the exporter's `Mk` returns an
//!   `owned Array<int>` and its `S` reads the array's Count; the importer
//!   used to see Count 0 — the array's element type did not survive the
//!   artifact boundary. The interface must be sufficient for a consumer to
//!   type-check the public surface with full signatures (the sentence above),
//!   so the importer's `Array<int>` is the exporter's `Array<int>` (§2.8.3
//!   rule 3: a constructed generic type is identified by its generic's
//!   identity plus the identities of its arguments), and the count is 2.

module App;

import U;

public class Program
  public static method Main(): int
    var x: Array<int> := U.Program.Mk();
    Console.WriteLine(U.Program.S(x).ToString());
    return 0;
  end Main;
end Program;
