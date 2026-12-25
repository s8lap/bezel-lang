//! case: s22_12_7157
//! doc: spec
//! section: 22.12
//! title: an imported generic's static cell is one cell under every name that reaches it
//! rule: There is one cell per declaring instantiation, whatever type name reaches it
//!   ... `D<string>._c` names the declaring type's cell at the substitution the base
//!   clause supplies — `B<string>._c` — and the two spellings are one cell
//!   ... exactly one copy of its static state and one recorded initialization
//! cites: 22.12, 2.8.3, 14.1
//! expect: run
//! stdout: 2 2 2 2 2 2
//! issue: 11304
//! notes: Harvested from the #3524 review's corpus-candidates
//!   (imp_derived_bare_int). The library declares the generic and its static
//!   cell; the application's class derives from it, so the base call counts in
//!   the cell the DECLARING module's constructor counts in, and the six
//!   readings name that one instantiation however they reach it: the
//!   application's inherited instance method, its inherited static method, the
//!   inherited instance method of the base, the qualified `G<int>.c`, the
//!   qualified `G<int>.Sg()`, and the inherited static method of the base.
//!   §22.12 says there is one cell per declaring instantiation, whatever type
//!   name reaches it, and §2.8.3 rule 4 says a constructed generic type is one
//!   type in the running process, with exactly one copy of its static state.
//!   MEASURED on this tree: `2 2 2 0 0 2` — the qualified spellings reach a
//!   second copy of the cell, which is the divergence issue #11304 describes
//!   ("a static field of an imported generic class exists twice"). The
//!   corpus's own search for this sentence ("There is one cell per declaring
//!   instantiation") found the row s22_12_0901, which reads the cell in one
//!   module; s22_12_9990 carries the same rule in the neighbouring sentence
//!   ("Each distinct instantiation has its own static state"), the same
//!   instantiation's cell shared by subclasses. This row reads the cell
//!   across the module boundary.
module Conf;
import System;
import Lib;

public class D: G<int>
  public method I(): int => c;
  public static method S(): int => c;
end D;

public class Program
  public static method Main(): int
    using var p := new D();
    using var q := new D();
    Console.WriteLine($"{q.I()} {D.S()} {q.M()} {G<int>.c} {G<int>.Sg()} {D.Sg()}");
    return 0;
  end Main;
end Program;
